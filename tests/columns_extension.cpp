// The Nautilus, Nemo and Caja modules, loaded for real by a stand-in for the
// file manager. Built once for each; no display needed.

#include "file_manager.h"

#include "helpers/synth_fits.h"
#include "helpers/test_env.h"

#include <gio/gio.h>
#include <gmodule.h>
#include <gtest/gtest.h>

#include <sys/stat.h>

#include <chrono>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

typedef FmType(FileInfo) FileInfo;
typedef FmType(InfoProvider) InfoProvider;
typedef FmType(ColumnProvider) ColumnProvider;
typedef FmType(MenuProvider) MenuProvider;
typedef FmType(OperationHandle) OperationHandle;
typedef FmType(OperationResult) OperationResult;
typedef FmType(FM_INTERFACE(InfoProvider)) InfoIface;
typedef FmType(FM_INTERFACE(ColumnProvider)) ColumnIface;
typedef FmType(FM_INTERFACE(MenuProvider)) MenuIface;
typedef FmType(FM_INTERFACE(FileInfo)) FileIface;

namespace {

// ---- A file as the file manager presents it ----

struct FakeState {
    fs::path path;
    std::map<std::string, std::string> attributes;
    int invalidated = 0;
};
struct FakeFile { GObject parent; FakeState* state; };
struct FakeFileClass { GObjectClass parent; };

FakeState& state(gpointer file) { return *static_cast<FakeFile*>(file)->state; }

void fake_file_iface(FileIface* i) {
    i->get_name = [](FileInfo* f) { return g_strdup(state(f).path.filename().c_str()); };
    i->get_location = [](FileInfo* f) { return g_file_new_for_path(state(f).path.c_str()); };
    i->is_directory = [](FileInfo* f) -> gboolean { return fs::is_directory(state(f).path); };
    i->add_string_attribute = [](FileInfo* f, const char* name, const char* value) {
        state(f).attributes[name] = value;
    };
    i->invalidate_extension_info = [](FileInfo* f) { ++state(f).invalidated; };
}

GType fake_file_get_type();
G_DEFINE_TYPE_WITH_CODE(FakeFile, fake_file, G_TYPE_OBJECT,
                        G_IMPLEMENT_INTERFACE(FM_(_TYPE_FILE_INFO), fake_file_iface))
void fake_file_init(FakeFile* f) { f->state = new FakeState; }
void fake_file_class_init(FakeFileClass* c) {
    G_OBJECT_CLASS(c)->finalize = [](GObject* o) {
        delete reinterpret_cast<FakeFile*>(o)->state;
        G_OBJECT_CLASS(fake_file_parent_class)->finalize(o);
    };
}

// ---- The module, as a file manager loads it ----

struct FakeModule { GTypeModule parent; };
struct FakeModuleClass { GTypeModuleClass parent; };
GType fake_module_get_type();
G_DEFINE_TYPE(FakeModule, fake_module, G_TYPE_TYPE_MODULE)
void fake_module_init(FakeModule*) {}
void (*g_initialize)(GTypeModule*) = nullptr;
void fake_module_class_init(FakeModuleClass* c) {
    G_TYPE_MODULE_CLASS(c)->load = [](GTypeModule* m) -> gboolean { g_initialize(m); return TRUE; };
    G_TYPE_MODULE_CLASS(c)->unload = [](GTypeModule*) {};
}

#define FM_TEXT_(x) #x
#define FM_TEXT(x) FM_TEXT_(x)

template <class F>
void find(GModule* m, const char* suffix, F& f) {
    gpointer p = nullptr;
    if (!g_module_symbol(m, (std::string(FM_TEXT(FM_LOWER)) + suffix).c_str(), &p)) p = nullptr;
    f = reinterpret_cast<F>(p);
}

GObject* provider() {
    static GObject* const instance = []() -> GObject* {
        GModule* m = g_module_open(COLUMNS_MODULE_PATH, static_cast<GModuleFlags>(G_MODULE_BIND_LOCAL));
        if (!m) { ADD_FAILURE() << g_module_error(); return nullptr; }
        void (*list_types)(const GType**, int*) = nullptr;
        find(m, "_module_initialize", g_initialize);
        find(m, "_module_list_types", list_types);
        if (!g_initialize || !list_types) { ADD_FAILURE() << "entry points missing"; return nullptr; }
        g_type_module_use(G_TYPE_MODULE(g_object_new(fake_module_get_type(), nullptr)));
        const GType* types = nullptr;
        int count = 0;
        list_types(&types, &count);
        return count == 1 ? G_OBJECT(g_object_new(types[0], nullptr)) : nullptr;
    }();
    return instance;
}

bool wait_for(const std::function<bool()>& ready) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (!ready()) {
        if (std::chrono::steady_clock::now() > end) return false;
        if (!g_main_context_iteration(nullptr, FALSE)) g_usleep(1000);
    }
    return true;
}

struct Request {
    FakeFile* file = nullptr;
    OperationHandle* handle = nullptr;
    OperationResult result = FM_(_OPERATION_FAILED);
    int answers = 0;
};

// NautilusColumns, NemoColumns or CajaColumns, to tell them apart in reports.
#define FileManager FmType(Columns)

class FileManager : public ::testing::Test {
protected:
    void SetUp() override {
        ASSERT_NE(provider(), nullptr);
        dir_ = fs::temp_directory_path() / ("nuxstellar_" FM_TEXT(FM_LOWER) "_" + std::to_string(wst::process_id()));
        fs::create_directories(dir_);
        wst::set_env_path("WINSTELLAR_CACHE_DB", dir_ / "cache.db");
        wst::set_env_path("NUXSTELLAR_COLUMNS_HELPER", NUXSTELLAR_COLUMNS_PATH);
    }
    void TearDown() override {
        for (auto* f : files_) g_object_unref(f);
        std::error_code ec;
        fs::remove_all(dir_, ec);
    }

    FakeFile* file(const fs::path& p) {
        auto* f = reinterpret_cast<FakeFile*>(g_object_new(fake_file_get_type(), nullptr));
        f->state->path = p;
        files_.push_back(f);
        return f;
    }
    FakeFile* frame(const char* name, const char* object) {
        const fs::path p = dir_ / name;
        std::vector<uint16_t> px(32 * 24, 500);
        EXPECT_FALSE(wst::write_synth_fits_u16(p.string(), 32, 24, px, {{"OBJECT", object}}, {}).empty());
        return file(p);
    }

    static void on_done(InfoProvider*, OperationHandle* handle, OperationResult result, gpointer data) {
        auto* r = static_cast<Request*>(data);
        EXPECT_EQ(handle, r->handle);
        r->result = result;
        ++r->answers;
    }
    // The way the three call a provider: they drop the closure right after.
    static void ask(Request& r, FakeFile* f) {
        r.file = f;
        GClosure* done = g_cclosure_new(G_CALLBACK(on_done), &r, nullptr);
        g_closure_set_marshal(done, g_cclosure_marshal_generic);
        r.result = fm_(_info_provider_update_file_info)(reinterpret_cast<InfoProvider*>(provider()),
                                                        reinterpret_cast<FileInfo*>(f), done, &r.handle);
        g_closure_unref(done);
    }
    static void cancel(Request& r) {
        fm_(_info_provider_cancel_update)(reinterpret_cast<InfoProvider*>(provider()), r.handle);
    }
    static std::string object_of(const Request& r) {
        const auto& a = r.file->state->attributes;
        const auto i = a.find("nuxstellar_object");
        return i == a.end() ? "<none>" : i->second;
    }
    void use_script(const std::string& body) {
        const fs::path p = dir_ / ("helper_" + std::to_string(++scripts_));
        std::ofstream(p) << "#!/bin/bash\n" << body;
        ::chmod(p.c_str(), 0755);
        wst::set_env_path("NUXSTELLAR_COLUMNS_HELPER", p);
    }
    // Ends the module's current helper, so that the next request starts another.
    void end_helper() {
        void (*shutdown)() = nullptr;
        GModule* m = g_module_open(COLUMNS_MODULE_PATH, static_cast<GModuleFlags>(G_MODULE_BIND_LOCAL));
        find(m, "_module_shutdown", shutdown);
        ASSERT_NE(shutdown, nullptr);
        shutdown();
    }

    fs::path dir_;
    std::vector<FakeFile*> files_;
    int scripts_ = 0;
};

}  // namespace

TEST_F(FileManager, OffersTheColumns) {
    GList* columns = fm_(_column_provider_get_columns)(reinterpret_cast<ColumnProvider*>(provider()));
    ASSERT_EQ(g_list_length(columns), 27u);
    char* attribute = nullptr;
    char* label = nullptr;
    float xalign = 0;
    g_object_get(g_list_nth_data(columns, 1), "attribute", &attribute, "label", &label, "xalign", &xalign, nullptr);
    EXPECT_STREQ(attribute, "nuxstellar_hfr");
    EXPECT_STREQ(label, "HFR (px)");
    EXPECT_FLOAT_EQ(xalign, 1.0f);
    g_free(attribute);
    g_free(label);
    g_list_free_full(columns, g_object_unref);
}

TEST_F(FileManager, FillsTheColumnsWithoutBlocking) {
    Request a, b, text, folder;
    ask(a, frame("a.fits", "M 31"));
    ask(b, frame("B.FIT", "M 42"));
    EXPECT_EQ(a.result, FM_(_OPERATION_IN_PROGRESS));
    EXPECT_TRUE(a.file->state->attributes.empty());
    ASSERT_TRUE(wait_for([&] { return a.answers && b.answers; }));
    EXPECT_EQ(a.result, FM_(_OPERATION_COMPLETE));
    EXPECT_EQ(object_of(a), "M 31");
    EXPECT_EQ(object_of(b), "M 42");
    EXPECT_EQ(a.file->state->attributes.size(), 27u);

    // Other files are answered at once, with every cell filled so they sort.
    std::ofstream(dir_ / "notes.txt") << "x";
    fs::create_directory(dir_ / "folder.fits");
    ask(text, file(dir_ / "notes.txt"));
    ask(folder, file(dir_ / "folder.fits"));
    for (const Request* r : {&text, &folder}) {
        EXPECT_EQ(r->result, FM_(_OPERATION_COMPLETE));
        EXPECT_EQ(r->answers, 0);
        EXPECT_EQ(r->file->state->attributes.size(), 27u);
        EXPECT_EQ(object_of(*r), "");
    }
}

TEST_F(FileManager, ForgetsCancelledRequests) {
    Request r[4];
    const char* names[] = {"1.fits", "2.fits", "3.fits", "4.fits"};
    for (int i = 0; i < 4; ++i) ask(r[i], frame(names[i], names[i]));
    cancel(r[0]);   // being read
    cancel(r[2]);   // waiting
    ASSERT_TRUE(wait_for([&] { return r[1].answers && r[3].answers; }));
    EXPECT_EQ(r[0].answers + r[2].answers, 0);
    EXPECT_TRUE(r[0].file->state->attributes.empty());
    EXPECT_EQ(object_of(r[1]), "2.fits");
    EXPECT_EQ(object_of(r[3]), "4.fits");
}

TEST_F(FileManager, SurvivesAHelperThatDies) {
    end_helper();
    // Dies on one file; answers the others with the file's own name in each cell.
    use_script(R"(while IFS= read -r -d '' p; do n=${p##*/}
        [ "$n" = bad.fits ] && kill -SEGV $$
        line=$n; for i in {2..27}; do line+=$'\t'$n; done; echo "$line"; done)");
    Request before, bad, after;
    ask(before, file(dir_ / "before.fits"));
    ask(bad, file(dir_ / "bad.fits"));
    ask(after, file(dir_ / "after.fits"));
    ASSERT_TRUE(wait_for([&] { return before.answers && bad.answers && after.answers; }));
    EXPECT_EQ(object_of(before), "before.fits");
    EXPECT_EQ(object_of(bad), "");
    EXPECT_EQ(object_of(after), "after.fits");
}

TEST_F(FileManager, AsksAgainWhenTheHelperDiedBetweenFiles) {
    end_helper();
    // Answers once, then exits: the next request meets a closed pipe.
    use_script(R"(IFS= read -r -d '' p; n=${p##*/}; line=$n; for i in {2..27}; do line+=$'\t'$n; done; echo "$line")");
    for (const char* name : {"1.fits", "2.fits", "3.fits"}) {
        Request r;
        ask(r, file(dir_ / name));
        ASSERT_TRUE(wait_for([&] { return r.answers > 0; }));
        EXPECT_EQ(object_of(r), name);
        g_usleep(50000);
    }
}

TEST_F(FileManager, DoesWithoutAHelper) {
    end_helper();
    wst::set_env_path("NUXSTELLAR_COLUMNS_HELPER", dir_ / "nowhere");
    Request r;
    ask(r, frame("a.fits", "M 31"));
    EXPECT_EQ(r.result, FM_(_OPERATION_COMPLETE));
    EXPECT_EQ(object_of(r), "");
}

TEST_F(FileManager, MeasuresTheSelection) {
    end_helper();
    auto* p = reinterpret_cast<MenuProvider*>(provider());
    auto* iface = static_cast<MenuIface*>(g_type_interface_peek(G_OBJECT_GET_CLASS(p), FM_(_TYPE_MENU_PROVIDER)));
    const auto items = [&](GList* files) {
#ifdef FM_HAS_WINDOW
        return iface->get_file_items(p, nullptr, files);
#else
        return iface->get_file_items(p, files);
#endif
    };
    const fs::path stars = dir_ / "stars.fits";
    ASSERT_FALSE(wst::write_synth_fits(stars.string(), wst::make_star_field(300, 200)).empty());
    std::ofstream(dir_ / "notes.txt") << "x";
    FakeFile* image = file(stars);
    FakeFile* second = frame("flat.fits", "x");
    GList* mixed = g_list_append(g_list_append(nullptr, image), file(dir_ / "notes.txt"));
    EXPECT_EQ(items(mixed), nullptr);
    EXPECT_EQ(items(nullptr), nullptr);
    g_list_free(mixed);

    GList* images = g_list_append(g_list_append(nullptr, image), second);
    GList* menu = items(images);
    g_list_free(images);
    ASSERT_EQ(g_list_length(menu), 1u);
    g_signal_emit_by_name(menu->data, "activate");
    g_list_free_full(menu, g_object_unref);   // the menu closes before the work is done
    ASSERT_TRUE(wait_for([&] { return image->state->invalidated && second->state->invalidated; }));

    Request r;   // the file manager asks again
    ask(r, image);
    ASSERT_TRUE(wait_for([&] { return r.answers > 0; }));
    EXPECT_NE(image->state->attributes["nuxstellar_stars"], "");
    EXPECT_NE(image->state->attributes["nuxstellar_hfr"], "");
}
