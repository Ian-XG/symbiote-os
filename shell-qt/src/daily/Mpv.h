#pragma once

#include <QLibrary>
#include <QString>
#include <cstddef>
#include <cstdint>

/* The part of libmpv (client API 2) that the player uses, found when it is
 * opened: this same program is the desktop, and must not carry every codec
 * there is from the moment one signs in. Names and numbers are the library's;
 * tests/mpv.cpp holds them against its headers. */
namespace Mpv {

struct Handle;
struct Render;

enum Format { None = 0, String = 1, Flag = 3, Int64 = 4, Double = 5, Node = 6, NodeArray = 7, NodeMap = 8 };
enum EventId { EvNone = 0, EvShutdown = 1, EvStartFile = 6, EvEndFile = 7, EvFileLoaded = 8, EvPropertyChange = 22 };
enum { EndError = 4 };
enum Param {
    PEnd = 0, PApiType = 1, PGlInit = 2, PGlFbo = 3, PFlipY = 4, PWayland = 9, PBlock = 12,
    PSwSize = 17, PSwFormat = 18, PSwStride = 19, PSwPointer = 20
};
enum { UpdateFrame = 1 };

struct NodeList;
struct NodeValue {
    union { char *string; int flag; int64_t int64; double real; NodeList *list; } u;
    int format;
};
struct NodeList { int num; NodeValue *values; char **keys; };
struct Event { int id; int error; uint64_t user; void *data; };
struct Property { const char *name; int format; void *data; };
struct EndFile { int reason; int error; };
struct RenderParam { int type; void *data; };
struct GlInit { void *(*address)(void *, const char *); void *ctx; };
struct GlFbo { int fbo, w, h, format; };

struct Api {
    Handle *(*create)() = nullptr;
    int (*initialize)(Handle *) = nullptr;
    void (*destroy)(Handle *) = nullptr;
    int (*option)(Handle *, const char *, const char *) = nullptr;
    int (*command)(Handle *, uint64_t, const char **) = nullptr;
    int (*commandNow)(Handle *, const char **) = nullptr;
    int (*observe)(Handle *, uint64_t, const char *, int) = nullptr;
    int (*set)(Handle *, const char *, const char *) = nullptr;
    Event *(*wait)(Handle *, double) = nullptr;
    void (*onWakeup)(Handle *, void (*)(void *), void *) = nullptr;
    const char *(*errorText)(int) = nullptr;
    int (*renderCreate)(Render **, Handle *, RenderParam *) = nullptr;
    void (*renderOnUpdate)(Render *, void (*)(void *), void *) = nullptr;
    uint64_t (*renderUpdate)(Render *) = nullptr;
    int (*render)(Render *, RenderParam *) = nullptr;
    void (*renderFree)(Render *) = nullptr;
    QString why;

    /** Once; `why` says what was wrong if there is none. */
    static const Api *get()
    {
        static Api api = load();
        return api.why.isEmpty() ? &api : nullptr;
    }

private:
    static Api load()
    {
        Api a;
        QLibrary lib(QStringLiteral("mpv"), 2);
        if (!lib.load()) {
            a.why = lib.errorString();
            return a;
        }
        bool all = true;
        const auto take = [&](auto &f, const char *name) {
            f = reinterpret_cast<std::decay_t<decltype(f)>>(lib.resolve(name));
            all = all && f;
        };
        take(a.create, "mpv_create"); take(a.initialize, "mpv_initialize"); take(a.destroy, "mpv_terminate_destroy");
        take(a.option, "mpv_set_option_string"); take(a.command, "mpv_command_async"); take(a.commandNow, "mpv_command");
        take(a.observe, "mpv_observe_property"); take(a.set, "mpv_set_property_string"); take(a.wait, "mpv_wait_event");
        take(a.onWakeup, "mpv_set_wakeup_callback"); take(a.errorText, "mpv_error_string");
        take(a.renderCreate, "mpv_render_context_create"); take(a.renderOnUpdate, "mpv_render_context_set_update_callback");
        take(a.renderUpdate, "mpv_render_context_update"); take(a.render, "mpv_render_context_render"); take(a.renderFree, "mpv_render_context_free");
        if (!all)
            a.why = QStringLiteral("libmpv is not the one this was made for");
        return a;
    }
};

} // namespace Mpv
