/* Columns for Nautilus, Nemo and Caja: what a night's frames are sorted by.
 *
 * The three share one extension interface under three names; this file is
 * compiled once for each (see file_manager.h).
 *
 * The file manager loads this into its own process and calls it on its main
 * thread, so nothing here touches a file: paths go to the nuxstellar-columns
 * program and its answers come back through the main loop. */

#include "file_manager.h"

#include <gio/gio.h>
#include <gmodule.h>
#include <string.h>

typedef FmType(FileInfo) FileInfo;
typedef FmType(InfoProvider) InfoProvider;
typedef FmType(OperationHandle) OperationHandle;
typedef FmType(OperationResult) OperationResult;

#define DONE FM_(_OPERATION_COMPLETE)

/* ---------------------------------------------------------------- columns */

typedef struct {
    const char* attribute;
    const char* title;
    gboolean numeric;
} ColumnDef;

static const ColumnDef kColumns[] = {
#define NUX_FIELD(id, key, title, decimals, numeric, shown) {"nuxstellar_" key, title, numeric},
#include "frame_fields.inc"
#undef NUX_FIELD
};

static const char* const kSuffixes[] = {
#define NUX_SUFFIX(group, suffix) "." suffix,
#include "image_suffixes.inc"
#undef NUX_SUFFIX
};

static gboolean is_image(FileInfo* file) {
    char* name = fm_(_file_info_get_name)(file);
    char* lower = name ? g_ascii_strdown(name, -1) : NULL;
    gboolean found = FALSE;
    for (gsize i = 0; lower && !found && i < G_N_ELEMENTS(kSuffixes); ++i)
        found = g_str_has_suffix(lower, kSuffixes[i]);
    g_free(lower);
    g_free(name);
    return found && !fm_(_file_info_is_directory)(file);
}

/* Every column of every file gets a value, if only an empty one: file managers
 * take a missing value as equal to any other, which would scramble the sort.
 * `line` is an answer of the helper, or NULL. */
static void set_columns(FileInfo* file, const char* line) {
    char** cells = g_strsplit(line ? line : "", "\t", -1);
    const gsize count = g_strv_length(cells);
    for (gsize i = 0; i < G_N_ELEMENTS(kColumns); ++i) {
        const char* text = count == G_N_ELEMENTS(kColumns) && g_utf8_validate(cells[i], -1, NULL) ? cells[i] : "";
        fm_(_file_info_add_string_attribute)(file, kColumns[i].attribute, text);
    }
    g_strfreev(cells);
}

/* ----------------------------------------------------------------- helper */

typedef struct {
    char* path;
    FileInfo* file;
    InfoProvider* provider;   /* NULL for a measurement */
    GClosure* done;           /* NULL for a measurement, or once cancelled */
    gboolean retried;
} Job;

/* One helper process, started when needed and stopped when idle. It gets one
 * file at a time, so a file that kills it is known and costs only itself. */
typedef struct {
    const char* option;
    GSubprocess* process;
    GDataInputStream* answers;
    GQueue waiting;
    Job* current;
    guint stop_timer;
} Helper;

static Helper reader = {NULL, NULL, NULL, G_QUEUE_INIT, NULL, 0};
/* Apart, so that columns keep appearing while a night of frames is measured. */
static Helper measurer = {"--measure", NULL, NULL, G_QUEUE_INIT, NULL, 0};

static void helper_next(Helper* h);

static void job_free(Job* job) {
    g_free(job->path);
    g_object_unref(job->file);
    g_clear_object(&job->provider);
    if (job->done) g_closure_unref(job->done);
    g_free(job);
}

static void job_finish(Job* job, const char* line) {
    if (!job->provider) {
        /* Measured: have the file manager ask again, now that the values are cached. */
        fm_(_file_info_invalidate_extension_info)(job->file);
    } else if (job->done) {
        set_columns(job->file, line);
        fm_(_info_provider_update_complete_invoke)(job->done, job->provider, (OperationHandle*)job, DONE);
    }
    job_free(job);
}

/* Closing its input ends the helper. */
static void helper_stop(Helper* h) {
    if (h->process) (void)g_output_stream_close(g_subprocess_get_stdin_pipe(h->process), NULL, NULL);
    g_clear_object(&h->answers);
    g_clear_object(&h->process);
}

static gboolean helper_start(Helper* h) {
    if (h->process) return TRUE;
    /* Writing to a helper that has died must be an error, not a signal that
     * ends the file manager. GSocket's class sees to that for the process. */
    static gsize once = 0;
    if (g_once_init_enter(&once)) {
        g_type_class_unref(g_type_class_ref(G_TYPE_SOCKET));
        g_once_init_leave(&once, 1);
    }
    const char* program = g_getenv("NUXSTELLAR_COLUMNS_HELPER");   /* for the tests */
    GSubprocessLauncher* launcher = g_subprocess_launcher_new(
        G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
    h->process = g_subprocess_launcher_spawn(launcher, NULL, program ? program : NUXSTELLAR_COLUMNS_HELPER,
                                             h->option, NULL);
    g_object_unref(launcher);
    if (!h->process) return FALSE;
    h->answers = g_data_input_stream_new(g_subprocess_get_stdout_pipe(h->process));
    return TRUE;
}

static gboolean on_idle_too_long(gpointer data) {
    Helper* h = data;
    h->stop_timer = 0;
    helper_stop(h);
    return G_SOURCE_REMOVE;
}

static void on_answer(GObject* stream, GAsyncResult* result, gpointer data) {
    Helper* h = data;
    char* line = g_data_input_stream_read_line_finish(G_DATA_INPUT_STREAM(stream), result, NULL, NULL);
    Job* job = h->current;
    h->current = NULL;
    if (!line) helper_stop(h);
    if (!line && !job->retried) {
        /* It may have died earlier, for another reason than this file. */
        job->retried = TRUE;
        g_queue_push_head(&h->waiting, job);
    } else {
        job_finish(job, line);
    }
    g_free(line);
    helper_next(h);
}

static void on_request_written(GObject* stream, GAsyncResult* result, gpointer data) {
    /* A failure shows as the end of the answers. */
    (void)g_output_stream_write_all_finish(G_OUTPUT_STREAM(stream), result, NULL, NULL);
    g_free(data);
}

static void helper_next(Helper* h) {
    if (h->current) return;
    if (h->stop_timer) {
        g_source_remove(h->stop_timer);
        h->stop_timer = 0;
    }
    while (!g_queue_is_empty(&h->waiting) && !helper_start(h)) job_finish(g_queue_pop_head(&h->waiting), NULL);
    if (g_queue_is_empty(&h->waiting)) {
        if (h->process) h->stop_timer = g_timeout_add_seconds(30, on_idle_too_long, h);
        return;
    }
    h->current = g_queue_pop_head(&h->waiting);
    char* request = g_strdup(h->current->path);
    g_output_stream_write_all_async(g_subprocess_get_stdin_pipe(h->process), request, strlen(request) + 1,
                                    G_PRIORITY_DEFAULT, NULL, on_request_written, request);
    g_data_input_stream_read_line_async(h->answers, G_PRIORITY_DEFAULT, NULL, on_answer, h);
}

static Job* helper_add(Helper* h, char* path, FileInfo* file) {
    Job* job = g_new0(Job, 1);
    job->path = path;
    job->file = g_object_ref(file);
    g_queue_push_tail(&h->waiting, job);
    return job;
}

/* --------------------------------------------------------------- provider */

typedef struct { GObject parent; } NuxColumns;
typedef struct { GObjectClass parent; } NuxColumnsClass;

static gpointer add_ref(gconstpointer object, gpointer data) {
    (void)data;
    return g_object_ref((gpointer)object);
}

static GList* get_columns(FmType(ColumnProvider)* provider) {
    (void)provider;
    /* Made once and kept: Nemo 6.4 frees memory it does not own when a column
     * is destroyed, so the last reference must never go. */
    static GList* columns = NULL;
    if (!columns) {
        for (gsize i = G_N_ELEMENTS(kColumns); i-- > 0;) {
            const ColumnDef* c = &kColumns[i];
            /* The name is what the user's list of visible columns remembers. */
            FmType(Column)* column = fm_(_column_new)(c->attribute, c->attribute, c->title, "NuxStellar");
            if (c->numeric) g_object_set(column, "xalign", 1.0f, NULL);
            columns = g_list_prepend(columns, column);
        }
    }
    return g_list_copy_deep(columns, add_ref, NULL);
}

/* NULL for a file without a local path. */
static char* path_of(FileInfo* file) {
    GFile* location = fm_(_file_info_get_location)(file);
    char* path = location ? g_file_get_path(location) : NULL;
    g_clear_object(&location);
    return path;
}

static OperationResult update_file_info(InfoProvider* provider, FileInfo* file, GClosure* done,
                                        OperationHandle** handle) {
    char* path = is_image(file) ? path_of(file) : NULL;
    if (!path || !helper_start(&reader)) {
        g_free(path);
        set_columns(file, NULL);
        return DONE;
    }
    Job* job = helper_add(&reader, path, file);
    job->provider = g_object_ref(provider);
    job->done = g_closure_ref(done);
    *handle = (OperationHandle*)job;
    helper_next(&reader);
    return FM_(_OPERATION_IN_PROGRESS);
}

static void cancel_update(InfoProvider* provider, OperationHandle* handle) {
    (void)provider;
    Job* job = (Job*)handle;
    if (g_queue_remove(&reader.waiting, job)) job_free(job);
    else if (job == reader.current) g_clear_pointer(&job->done, g_closure_unref);
}

static void on_measure(GObject* item, gpointer data) {
    (void)data;
    for (GList* l = g_object_get_data(item, "nuxstellar-files"); l; l = l->next) {
        char* path = path_of(l->data);
        if (path) helper_add(&measurer, path, l->data);
    }
    helper_next(&measurer);
}

static void free_files(gpointer files) { fm_(_file_info_list_free)(files); }

/* Stars and HFR need the whole picture, too much to read unasked for every
 * folder on a network share. */
static GList* get_file_items(FmType(MenuProvider)* provider, FM_WINDOW_PARAMETER GList* files) {
    (void)provider;
    if (!files) return NULL;
    for (GList* l = files; l; l = l->next)
        if (!is_image(l->data)) return NULL;
    FmType(MenuItem)* item = fm_(_menu_item_new)("NuxStellar::measure", "Measure with NuxStellar",
                                                 "Fill the star count, HFR and pixel columns",
                                                 "works.caelo.NuxStellar");
    g_object_set_data_full(G_OBJECT(item), "nuxstellar-files", fm_(_file_info_list_copy)(files), free_files);
    g_signal_connect(item, "activate", G_CALLBACK(on_measure), NULL);
    return g_list_append(NULL, item);
}

static void column_provider_init(FmType(FM_INTERFACE(ColumnProvider))* i) { i->get_columns = get_columns; }
static void menu_provider_init(FmType(FM_INTERFACE(MenuProvider))* i) { i->get_file_items = get_file_items; }
static void info_provider_init(FmType(FM_INTERFACE(InfoProvider))* i) {
    i->update_file_info = update_file_info;
    i->cancel_update = cancel_update;
}

static GType nux_columns_get_type(void);
G_DEFINE_DYNAMIC_TYPE_EXTENDED(NuxColumns, nux_columns, G_TYPE_OBJECT, 0,
    G_IMPLEMENT_INTERFACE_DYNAMIC(FM_(_TYPE_COLUMN_PROVIDER), column_provider_init)
    G_IMPLEMENT_INTERFACE_DYNAMIC(FM_(_TYPE_INFO_PROVIDER), info_provider_init)
    G_IMPLEMENT_INTERFACE_DYNAMIC(FM_(_TYPE_MENU_PROVIDER), menu_provider_init))

static void nux_columns_init(NuxColumns* self) { (void)self; }
static void nux_columns_class_init(NuxColumnsClass* klass) { (void)klass; }
static void nux_columns_class_finalize(NuxColumnsClass* klass) { (void)klass; }

/* ----------------------------------------------------------------- module */

G_MODULE_EXPORT void fm_(_module_initialize)(GTypeModule* module);
G_MODULE_EXPORT void fm_(_module_shutdown)(void);
G_MODULE_EXPORT void fm_(_module_list_types)(const GType** types, int* count);

void fm_(_module_initialize)(GTypeModule* module) { nux_columns_register_type(module); }

void fm_(_module_shutdown)(void) {
    helper_stop(&reader);
    helper_stop(&measurer);
}

void fm_(_module_list_types)(const GType** types, int* count) {
    static GType list[1];
    list[0] = nux_columns_get_type();
    *types = list;
    *count = 1;
}
