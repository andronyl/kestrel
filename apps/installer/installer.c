/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * The graphical installer: a GTK assistant in front of kestrel-install.
 *
 * It lists the disks (whole disks only, from /dev), lets the user pick
 * one and name the machine, asks for confirmation, then runs
 * "kestrel-install -m" and follows its progress lines ("step N/M TEXT",
 * "progress PCT", "error TEXT", "done") with a progress bar and a log.
 */
#include <errno.h>
#include <fcntl.h>
#include <gtk/gtk.h>
#include <stdint.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define BLKGETSIZE64	0x80041272

enum { PAGE_WELCOME, PAGE_DISK, PAGE_CONFIRM, PAGE_PROGRESS, PAGE_DONE };
enum { COL_NAME, COL_SIZE, COL_MODEL, COL_BYTES, NCOLS };

static struct {
	GtkWidget	*assistant;
	GtkWidget	*disks;		/* GtkTreeView */
	GtkListStore	*store;
	GtkWidget	*hostname;
	GtkWidget	*summary;	/* confirmation text */
	GtkWidget	*step;
	GtkWidget	*bar;
	GtkTextBuffer	*log;
	GtkWidget	*result;
	GtkWidget	*restart;
	char		disk[64];
	gboolean	failed;
} ui;

/* ------------------------------------------------------------ the disks */

/* Whole disks: sda, hdb, vdc, nvme0n1; not sda1 or nvme0n1p2. */
static gboolean whole_disk(const char *name)
{
	size_t len = strlen(name);

	if (g_str_has_prefix(name, "nvme"))
		return strchr(name, 'p') == NULL && strchr(name, 'n') != NULL;
	if (len < 3 || (strncmp(name, "sd", 2) && strncmp(name, "hd", 2) &&
	    strncmp(name, "vd", 2)))
		return FALSE;
	return !g_ascii_isdigit(name[len - 1]);
}

/* A model string, if the kernel lists one in /proc/disks. */
static char *disk_model(const char *name)
{
	char *text, *model = NULL, **lines;

	if (!g_file_get_contents("/proc/disks", &text, NULL, NULL))
		return g_strdup("");
	lines = g_strsplit(text, "\n", -1);
	for (char **l = lines; *l && !model; l++) {
		char **f = g_strsplit_set(*l, " \t", 2);
		if (f[0] && f[1] && !strcmp(f[0], name))
			model = g_strdup(g_strstrip(f[1]));
		g_strfreev(f);
	}
	g_strfreev(lines);
	g_free(text);
	return model ? model : g_strdup("");
}

static void fill_disks(void)
{
	GDir *dir = g_dir_open("/dev", 0, NULL);
	const char *name;
	GtkTreeIter it;

	gtk_list_store_clear(ui.store);
	if (!dir)
		return;
	while ((name = g_dir_read_name(dir))) {
		char path[80];
		uint64_t bytes;
		int fd;

		if (!whole_disk(name))
			continue;
		snprintf(path, sizeof(path), "/dev/%s", name);
		if ((fd = open(path, O_RDONLY)) < 0)
			continue;
		if (ioctl(fd, BLKGETSIZE64, &bytes) < 0) {
			close(fd);
			continue;
		}
		close(fd);
		char *size = g_format_size(bytes);
		char *model = disk_model(name);
		gtk_list_store_append(ui.store, &it);
		gtk_list_store_set(ui.store, &it, COL_NAME, name, COL_SIZE, size,
		    COL_MODEL, model, COL_BYTES, (guint64)bytes, -1);
		g_free(size);
		g_free(model);
	}
	g_dir_close(dir);
}

static gboolean chosen(char *name, size_t len, guint64 *bytes)
{
	GtkTreeSelection *sel = gtk_tree_view_get_selection(
	    GTK_TREE_VIEW(ui.disks));
	GtkTreeModel *model;
	GtkTreeIter it;
	char *n;

	if (!gtk_tree_selection_get_selected(sel, &model, &it))
		return FALSE;
	gtk_tree_model_get(model, &it, COL_NAME, &n, COL_BYTES, bytes, -1);
	g_strlcpy(name, n, len);
	g_free(n);
	return TRUE;
}

/* The disk page is complete with a disk of 1 GiB or more chosen. */
static void disk_changed(void)
{
	char name[64];
	guint64 bytes = 0;
	gboolean ok = chosen(name, sizeof(name), &bytes) &&
	    bytes >= (1ULL << 30) && *gtk_entry_get_text(
	    GTK_ENTRY(ui.hostname));
	GtkWidget *page = gtk_assistant_get_nth_page(
	    GTK_ASSISTANT(ui.assistant), PAGE_DISK);

	gtk_assistant_set_page_complete(GTK_ASSISTANT(ui.assistant), page, ok);
}

/* ------------------------------------------------------------ the run */

static void log_line(const char *text)
{
	GtkTextIter end;

	gtk_text_buffer_get_end_iter(ui.log, &end);
	gtk_text_buffer_insert(ui.log, &end, text, -1);
	gtk_text_buffer_insert(ui.log, &end, "\n", 1);
}

static void finish(gboolean ok, const char *why)
{
	GtkAssistant *a = GTK_ASSISTANT(ui.assistant);

	ui.failed = !ok;
	gtk_label_set_text(GTK_LABEL(ui.result), ok ?
	    "Kestrel is installed. Remove the installation medium, then "
	    "restart the computer to start Kestrel from the disk." :
	    why ? why : "The installation failed. The log shows why.");
	gtk_widget_set_visible(ui.restart, ok);
	gtk_assistant_set_page_complete(a, gtk_assistant_get_nth_page(a,
	    PAGE_PROGRESS), TRUE);
	gtk_assistant_next_page(a);
}

static gboolean on_output(GIOChannel *ch, GIOCondition cond, gpointer data)
{
	char *line = NULL;
	gsize len;
	GIOStatus st = g_io_channel_read_line(ch, &line, &len, NULL, NULL);

	if (st == G_IO_STATUS_NORMAL && line) {
		g_strchomp(line);
		if (g_str_has_prefix(line, "step ")) {
			char *text = strchr(line + 5, ' ');
			gtk_label_set_text(GTK_LABEL(ui.step), text ? text + 1 :
			    line);
			log_line(line + 5);
		} else if (g_str_has_prefix(line, "progress ")) {
			gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(ui.bar),
			    atoi(line + 9) / 100.0);
		} else if (g_str_has_prefix(line, "error ")) {
			log_line(line);
			finish(FALSE, line + 6);
		} else if (!strcmp(line, "done")) {
			finish(TRUE, NULL);
		} else {
			log_line(line);
		}
		g_free(line);
		return TRUE;
	}
	g_free(line);
	if (st == G_IO_STATUS_AGAIN)
		return TRUE;
	/* End of output without "done" or "error": the program died. */
	if (gtk_assistant_get_current_page(GTK_ASSISTANT(ui.assistant)) ==
	    PAGE_PROGRESS)
		finish(FALSE, NULL);
	return FALSE;
}

static void start_install(void)
{
	const char *host = gtk_entry_get_text(GTK_ENTRY(ui.hostname));
	char *argv[] = { "kestrel-install", "-m", "-H", (char *)host, ui.disk,
	    NULL };
	GError *err = NULL;
	int out, errfd;

	if (!g_spawn_async_with_pipes(NULL, argv, NULL, G_SPAWN_SEARCH_PATH |
	    G_SPAWN_DO_NOT_REAP_CHILD, NULL, NULL, NULL, NULL, &out, &errfd,
	    &err)) {
		log_line(err->message);
		finish(FALSE, err->message);
		g_error_free(err);
		return;
	}
	GIOChannel *ch = g_io_channel_unix_new(out);
	g_io_add_watch(ch, G_IO_IN | G_IO_HUP, on_output, NULL);
	g_io_channel_unref(ch);
	ch = g_io_channel_unix_new(errfd);	/* tools' own messages */
	g_io_add_watch(ch, G_IO_IN | G_IO_HUP, on_output, NULL);
	g_io_channel_unref(ch);
}

static void on_prepare(GtkAssistant *a, GtkWidget *page, gpointer data)
{
	int n = gtk_assistant_get_current_page(a);
	guint64 bytes;

	if (n == PAGE_DISK) {
		fill_disks();
		disk_changed();
	} else if (n == PAGE_CONFIRM) {
		char name[48];
		chosen(name, sizeof(name), &bytes);
		snprintf(ui.disk, sizeof(ui.disk), "/dev/%s", name);
		char *size = g_format_size(bytes);
		char *text = g_strdup_printf(
		    "Kestrel will be installed on <b>%s</b> (%s), as <b>%s</b>."
		    "\n\n<b>Everything on this disk will be erased.</b>\n\n"
		    "The disk will be partitioned for both BIOS and UEFI "
		    "computers.", ui.disk, size,
		    gtk_entry_get_text(GTK_ENTRY(ui.hostname)));
		gtk_label_set_markup(GTK_LABEL(ui.summary), text);
		g_free(text);
		g_free(size);
	} else if (n == PAGE_PROGRESS) {
		gtk_assistant_set_page_complete(a, page, FALSE);
		start_install();
	}
}

static void on_restart(GtkButton *b, gpointer data)
{
	char *argv[] = { "reboot", NULL };

	g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL,
	    NULL);
}

/* ------------------------------------------------------------ the pages */

static GtkWidget *text_page(const char *markup)
{
	GtkWidget *label = gtk_label_new(NULL);

	gtk_label_set_markup(GTK_LABEL(label), markup);
	gtk_label_set_line_wrap(GTK_LABEL(label), TRUE);
	gtk_label_set_xalign(GTK_LABEL(label), 0);
	gtk_label_set_yalign(GTK_LABEL(label), 0);
	gtk_container_set_border_width(GTK_CONTAINER(label), 12);
	return label;
}

static GtkWidget *disk_page(void)
{
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	const char *titles[] = { "Disk", "Size", "Model" };

	gtk_container_set_border_width(GTK_CONTAINER(box), 12);
	gtk_box_pack_start(GTK_BOX(box), text_page(
	    "Choose the disk to install Kestrel on. Kestrel needs the whole "
	    "disk, of 1 GB or more."), FALSE, FALSE, 0);
	ui.store = gtk_list_store_new(NCOLS, G_TYPE_STRING, G_TYPE_STRING,
	    G_TYPE_STRING, G_TYPE_UINT64);
	ui.disks = gtk_tree_view_new_with_model(GTK_TREE_MODEL(ui.store));
	for (int i = 0; i < 3; i++)
		gtk_tree_view_append_column(GTK_TREE_VIEW(ui.disks),
		    gtk_tree_view_column_new_with_attributes(titles[i],
		    gtk_cell_renderer_text_new(), "text", i, NULL));
	g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(ui.disks)),
	    "changed", G_CALLBACK(disk_changed), NULL);
	gtk_container_add(GTK_CONTAINER(scroll), ui.disks);
	gtk_widget_set_size_request(scroll, -1, 160);
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);

	GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
	gtk_box_pack_start(GTK_BOX(row), gtk_label_new("Computer name:"),
	    FALSE, FALSE, 0);
	ui.hostname = gtk_entry_new();
	gtk_entry_set_text(GTK_ENTRY(ui.hostname), "kestrel");
	g_signal_connect(ui.hostname, "changed", G_CALLBACK(disk_changed),
	    NULL);
	gtk_box_pack_start(GTK_BOX(row), ui.hostname, TRUE, TRUE, 0);
	gtk_box_pack_start(GTK_BOX(box), row, FALSE, FALSE, 0);
	return box;
}

static GtkWidget *progress_page(void)
{
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	GtkWidget *view = gtk_text_view_new();

	gtk_container_set_border_width(GTK_CONTAINER(box), 12);
	ui.step = gtk_label_new("Starting");
	gtk_label_set_xalign(GTK_LABEL(ui.step), 0);
	ui.bar = gtk_progress_bar_new();
	gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(view), TRUE);
	ui.log = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
	gtk_container_add(GTK_CONTAINER(scroll), view);
	gtk_box_pack_start(GTK_BOX(box), ui.step, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(box), ui.bar, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
	return box;
}

static GtkWidget *done_page(void)
{
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);

	gtk_container_set_border_width(GTK_CONTAINER(box), 12);
	ui.result = text_page("");
	ui.restart = gtk_button_new_with_label("Restart now");
	g_signal_connect(ui.restart, "clicked", G_CALLBACK(on_restart), NULL);
	gtk_box_pack_start(GTK_BOX(box), ui.result, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(box), ui.restart, FALSE, FALSE, 0);
	return box;
}

static void add_page(GtkWidget *page, const char *title,
    GtkAssistantPageType type, gboolean complete)
{
	GtkAssistant *a = GTK_ASSISTANT(ui.assistant);

	gtk_assistant_append_page(a, page);
	gtk_assistant_set_page_title(a, page, title);
	gtk_assistant_set_page_type(a, page, type);
	gtk_assistant_set_page_complete(a, page, complete);
}

int main(int argc, char **argv)
{
	gtk_init(&argc, &argv);
	ui.assistant = gtk_assistant_new();
	gtk_window_set_title(GTK_WINDOW(ui.assistant), "Install Kestrel");
	gtk_window_set_default_size(GTK_WINDOW(ui.assistant), 640, 440);
	gtk_window_set_icon_name(GTK_WINDOW(ui.assistant),
	    "system-software-install");

	add_page(text_page(
	    "<big><b>Install Kestrel</b></big>\n\n"
	    "This puts the system you are running on a hard disk, so the "
	    "computer can start Kestrel without the installation medium.\n\n"
	    "Kestrel takes a whole disk, and installs a boot loader that "
	    "works with both BIOS and UEFI firmware."),
	    "Welcome", GTK_ASSISTANT_PAGE_INTRO, TRUE);
	add_page(disk_page(), "Disk", GTK_ASSISTANT_PAGE_CONTENT, FALSE);
	ui.summary = text_page("");
	add_page(ui.summary, "Confirm", GTK_ASSISTANT_PAGE_CONFIRM, TRUE);
	add_page(progress_page(), "Installing", GTK_ASSISTANT_PAGE_PROGRESS,
	    FALSE);
	add_page(done_page(), "Finished", GTK_ASSISTANT_PAGE_SUMMARY, TRUE);

	g_signal_connect(ui.assistant, "prepare", G_CALLBACK(on_prepare),
	    NULL);
	g_signal_connect(ui.assistant, "cancel", G_CALLBACK(gtk_main_quit),
	    NULL);
	g_signal_connect(ui.assistant, "close", G_CALLBACK(gtk_main_quit),
	    NULL);
	g_signal_connect(ui.assistant, "destroy", G_CALLBACK(gtk_main_quit),
	    NULL);
	gtk_widget_show_all(ui.assistant);
	gtk_widget_hide(ui.restart);
	gtk_main();
	return 0;
}
