#pragma once
#include <d3d11.h>

#include <memory>
#include <string>
#include <vector>

// Thin wrapper around libmpv, loaded at runtime from libmpv-2.dll.
// Builds without mpv headers too; init() then simply fails.
class MpvPlayer {
public:
    MpvPlayer();
    ~MpvPlayer();

    static bool compiledIn();
    bool init(ID3D11Device* device, int volume, const std::string& hwdec);
    bool ready() const;
    void loadFile(const std::wstring& path);
    void command(const char* a, const char* b = nullptr, const char* c = nullptr, const char* d = nullptr);
    void commandv(const std::vector<std::string>& args);
    double getDouble(const char* name, double def = 0.0);
    bool getFlag(const char* name, bool def = false);
    void pumpEvents();
    void render(ID3D11Texture2D* target);
    void reportSwap();
    void shutdown();

private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};
