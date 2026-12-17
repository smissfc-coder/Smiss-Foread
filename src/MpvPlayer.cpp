#include "MpvPlayer.h"

#include <windows.h>

#include <cstdio>

#ifdef SMISS_HAVE_MPV
#include <mpv/client.h>
#include <mpv/render.h>
#include <mpv/render_d3d11.h>

struct MpvPlayer::Impl {
    HMODULE dll = nullptr;
    mpv_handle* h = nullptr;
    mpv_render_context* ctx = nullptr;
    decltype(&mpv_create) fCreate = nullptr;
    decltype(&mpv_initialize) fInit = nullptr;
    decltype(&mpv_terminate_destroy) fDestroy = nullptr;
    decltype(&mpv_set_option_string) fSetOpt = nullptr;
    decltype(&mpv_command) fCommand = nullptr;
    decltype(&mpv_get_property) fGet = nullptr;
    decltype(&mpv_wait_event) fWait = nullptr;
    decltype(&mpv_render_context_create) fRcCreate = nullptr;
    decltype(&mpv_render_context_render) fRcRender = nullptr;
    decltype(&mpv_render_context_free) fRcFree = nullptr;
    decltype(&mpv_render_context_report_swap) fRcSwap = nullptr;
    decltype(&mpv_render_context_update) fRcUpdate = nullptr;
};

template <class F>
static bool sym(HMODULE m, const char* name, F& f) {
    f = reinterpret_cast<F>(GetProcAddress(m, name));
    return f != nullptr;
}

static std::string toUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

MpvPlayer::MpvPlayer() : p_(std::make_unique<Impl>()) {}
MpvPlayer::~MpvPlayer() { shutdown(); }

bool MpvPlayer::compiledIn() { return true; }

bool MpvPlayer::ready() const { return p_ && p_->ctx != nullptr; }

bool MpvPlayer::init(ID3D11Device* device, int volume, const std::string& hwdec) {
    if (ready()) return true;
    Impl& m = *p_;

    m.dll = LoadLibraryW(L"libmpv-2.dll");
    if (!m.dll) m.dll = LoadLibraryW(L"mpv-2.dll");
    if (!m.dll) {
        std::fprintf(stderr, "libmpv-2.dll not found next to the exe.\n");
        return false;
    }

    bool ok = sym(m.dll, "mpv_create", m.fCreate) && sym(m.dll, "mpv_initialize", m.fInit) &&
              sym(m.dll, "mpv_terminate_destroy", m.fDestroy) && sym(m.dll, "mpv_set_option_string", m.fSetOpt) &&
              sym(m.dll, "mpv_command", m.fCommand) && sym(m.dll, "mpv_get_property", m.fGet) &&
              sym(m.dll, "mpv_wait_event", m.fWait) &&
              sym(m.dll, "mpv_render_context_create", m.fRcCreate) &&
              sym(m.dll, "mpv_render_context_render", m.fRcRender) &&
              sym(m.dll, "mpv_render_context_free", m.fRcFree) &&
              sym(m.dll, "mpv_render_context_report_swap", m.fRcSwap) &&
              sym(m.dll, "mpv_render_context_update", m.fRcUpdate);
    if (!ok) {
        std::fprintf(stderr, "libmpv-2.dll is missing required functions.\n");
        shutdown();
        return false;
    }

    m.h = m.fCreate();
    if (!m.h) {
        shutdown();
        return false;
    }
    m.fSetOpt(m.h, "vo", "libmpv");
    m.fSetOpt(m.h, "hwdec", hwdec.c_str());
    m.fSetOpt(m.h, "keep-open", "yes");
    m.fSetOpt(m.h, "idle", "yes");
    m.fSetOpt(m.h, "osc", "no");
    m.fSetOpt(m.h, "input-default-bindings", "no");
    m.fSetOpt(m.h, "input-vo-keyboard", "no");
    std::string vol = std::to_string(volume);
    m.fSetOpt(m.h, "volume", vol.c_str());

    if (m.fInit(m.h) < 0) {
        std::fprintf(stderr, "mpv_initialize failed.\n");
        shutdown();
        return false;
    }

    mpv_d3d11_init_params init = {device};
    mpv_render_param params[] = {
        {MPV_RENDER_PARAM_API_TYPE, (void*)MPV_RENDER_API_TYPE_D3D11},
        {MPV_RENDER_PARAM_D3D11_INIT_PARAMS, &init},
        {MPV_RENDER_PARAM_INVALID, nullptr},
    };
    if (m.fRcCreate(&m.ctx, m.h, params) < 0) {
        std::fprintf(stderr, "mpv D3D11 render context failed. This libmpv build may lack the D3D11 backend.\n");
        shutdown();
        return false;
    }
    return true;
}

void MpvPlayer::loadFile(const std::wstring& path) {
    std::string u = toUtf8(path);
    command("loadfile", u.c_str(), "replace");
}

void MpvPlayer::command(const char* a, const char* b, const char* c, const char* d) {
    if (!p_ || !p_->h) return;
    const char* args[] = {a, b, c, d, nullptr};
    p_->fCommand(p_->h, args);
}

void MpvPlayer::commandv(const std::vector<std::string>& args) {
    if (!p_ || !p_->h || args.empty()) return;
    std::vector<const char*> v;
    for (const auto& s : args) v.push_back(s.c_str());
    v.push_back(nullptr);
    p_->fCommand(p_->h, v.data());
}

double MpvPlayer::getDouble(const char* name, double def) {
    if (!p_ || !p_->h || !p_->fGet) return def;
    double v = 0.0;
    if (p_->fGet(p_->h, name, MPV_FORMAT_DOUBLE, &v) < 0) return def;
    return v;
}

bool MpvPlayer::getFlag(const char* name, bool def) {
    if (!p_ || !p_->h || !p_->fGet) return def;
    int v = 0;
    if (p_->fGet(p_->h, name, MPV_FORMAT_FLAG, &v) < 0) return def;
    return v != 0;
}

void MpvPlayer::pumpEvents() {
    if (!p_ || !p_->h) return;
    for (int i = 0; i < 64; ++i) {
        mpv_event* e = p_->fWait(p_->h, 0);
        if (!e || e->event_id == MPV_EVENT_NONE) break;
    }
}

void MpvPlayer::render(ID3D11Texture2D* target) {
    if (!ready()) return;
    p_->fRcUpdate(p_->ctx);
    mpv_d3d11_fbo fbo = {target};
    int block = 0;
    mpv_render_param params[] = {
        {MPV_RENDER_PARAM_D3D11_FBO, &fbo},
        {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &block},
        {MPV_RENDER_PARAM_INVALID, nullptr},
    };
    p_->fRcRender(p_->ctx, params);
}

void MpvPlayer::reportSwap() {
    if (ready()) p_->fRcSwap(p_->ctx);
}

void MpvPlayer::shutdown() {
    if (!p_) return;
    Impl& m = *p_;
    if (m.ctx && m.fRcFree) m.fRcFree(m.ctx);
    m.ctx = nullptr;
    if (m.h && m.fDestroy) m.fDestroy(m.h);
    m.h = nullptr;
    if (m.dll) FreeLibrary(m.dll);
    m.dll = nullptr;
}

#else

struct MpvPlayer::Impl {};

MpvPlayer::MpvPlayer() : p_(std::make_unique<Impl>()) {}
MpvPlayer::~MpvPlayer() = default;
bool MpvPlayer::compiledIn() { return false; }
bool MpvPlayer::ready() const { return false; }
bool MpvPlayer::init(ID3D11Device*, int, const std::string&) {
    std::fprintf(stderr, "Built without libmpv headers (put them in third_party/mpv/include/mpv and re-run cmake).\n");
    return false;
}
void MpvPlayer::loadFile(const std::wstring&) {}
void MpvPlayer::command(const char*, const char*, const char*, const char*) {}
void MpvPlayer::commandv(const std::vector<std::string>&) {}
double MpvPlayer::getDouble(const char*, double def) { return def; }
bool MpvPlayer::getFlag(const char*, bool def) { return def; }
void MpvPlayer::pumpEvents() {}
void MpvPlayer::render(ID3D11Texture2D*) {}
void MpvPlayer::reportSwap() {}
void MpvPlayer::shutdown() {}

#endif
