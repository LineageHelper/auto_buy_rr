// Авто-обновление из GitHub Releases.
#pragma once
#include <winhttp.h>
#include <bcrypt.h>
#include "core.h"

struct Release {
    int build = -1;
    std::wstring exeUrl, shaUrl;
};

// Достаём из ответа /releases/latest номер сборки (тег build-N) и ссылки на файлы.
inline bool ParseRelease(const std::string& json, Release& r) {
    auto value = [&](const std::string& key, size_t& pos, std::string& out) {
        size_t k = json.find("\"" + key + "\"", pos);
        if (k == std::string::npos) return false;
        size_t i = k + key.size() + 2;
        while (i < json.size() && (json[i] == ' ' || json[i] == ':' || json[i] == '\n')) ++i;
        if (i >= json.size() || json[i] != '"') return false;
        size_t e = json.find('"', i + 1);
        if (e == std::string::npos) return false;
        out = json.substr(i + 1, e - i - 1);
        pos = e + 1;
        return true;
    };
    size_t pos = 0;
    std::string tag, url;
    if (!value("tag_name", pos, tag) || tag.rfind("build-", 0) != 0) return false;
    r.build = atoi(tag.c_str() + 6);
    auto ends = [](const std::string& s, const std::string& e) {
        return s.size() >= e.size() && s.compare(s.size() - e.size(), e.size(), e) == 0;
    };
    pos = 0;
    while (value("browser_download_url", pos, url)) {
        if (url.rfind("https://github.com/", 0) != 0) continue;
        if (ends(url, "/AutoBuy.exe")) r.exeUrl = Widen(url);
        if (ends(url, "/AutoBuy.exe.sha256")) r.shaUrl = Widen(url);
    }
    return r.build >= 0 && !r.exeUrl.empty() && !r.shaUrl.empty();
}

inline bool HttpGet(const std::wstring& url, std::string& out, std::wstring& err) {
    URL_COMPONENTS u = {};
    u.dwStructSize = sizeof u;
    wchar_t host[256], path[2048];
    u.lpszHostName = host;
    u.dwHostNameLength = 256;
    u.lpszUrlPath = path;
    u.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &u) || u.nScheme != INTERNET_SCHEME_HTTPS) {
        err = L"неверный адрес";
        return false;
    }
    bool ok = false;
    out.clear();
    HINTERNET s = WinHttpOpen(L"AutoBuy-updater", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0);
    HINTERNET c = s ? WinHttpConnect(s, host, u.nPort, 0) : nullptr;
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path, nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE) : nullptr;
    if (r) {
        WinHttpSetTimeouts(r, 10000, 10000, 15000, 30000);
        DWORD status = 0, len = sizeof status;
        if (WinHttpSendRequest(r, nullptr, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr) &&
            WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &len, nullptr)) {
            if (status == 200) {
                char buf[65536];
                DWORD got = 0;
                while ((ok = WinHttpReadData(r, buf, sizeof buf, &got) != FALSE) && got) {
                    out.append(buf, got);
                    if (out.size() > 100u * 1024 * 1024) { ok = false; break; }
                }
            } else {
                err = L"HTTP " + std::to_wstring(status);
            }
        }
    }
    if (!ok && err.empty()) err = L"нет связи (" + std::to_wstring(GetLastError()) + L")";
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
    return ok;
}

inline std::string Sha256Hex(const std::string& data) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE h = nullptr;
    unsigned char d[32];
    std::string hex;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0) {
        if (BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0) == 0) {
            if (BCryptHashData(h, (PUCHAR)data.data(), (ULONG)data.size(), 0) == 0 && BCryptFinishHash(h, d, 32, 0) == 0)
                for (unsigned char b : d) {
                    hex += "0123456789abcdef"[b >> 4];
                    hex += "0123456789abcdef"[b & 15];
                }
            BCryptDestroyHash(h);
        }
        BCryptCloseAlgorithmProvider(alg, 0);
    }
    return hex;
}

// Запущенный exe нельзя перезаписать, но можно переименовать.
inline bool SwapExe(const std::wstring& exe, const std::wstring& fresh) {
    std::wstring old = exe + L".old";
    DeleteFileW(old.c_str());
    if (!MoveFileW(exe.c_str(), old.c_str())) return false;
    if (!MoveFileW(fresh.c_str(), exe.c_str())) {
        MoveFileW(old.c_str(), exe.c_str());
        return false;
    }
    return true;
}

struct UpdateResult {
    bool found = false;   // новая версия скачана и проверена
    int build = -1;
    std::wstring file, message;
};

inline UpdateResult CheckUpdate(const std::wstring& repo, int current, const std::wstring& exe) {
    UpdateResult res;
    std::string body, sha, bin;
    std::wstring err;
    Release r;
    if (!HttpGet(L"https://api.github.com/repos/" + repo + L"/releases/latest", body, err)) {
        res.message = L"Обновление: " + err;
        return res;
    }
    if (!ParseRelease(body, r)) {
        res.message = L"Обновление: в релизе нет нужных файлов";
        return res;
    }
    res.build = r.build;
    if (r.build <= current) {
        res.message = L"Обновлений нет (сборка " + std::to_wstring(current) + L")";
        return res;
    }
    if (!HttpGet(r.shaUrl, sha, err) || !HttpGet(r.exeUrl, bin, err)) {
        res.message = L"Обновление: не скачалось, " + err;
        return res;
    }
    if (sha.size() < 64 || Sha256Hex(bin) != sha.substr(0, 64) || bin.size() < 2 || bin[0] != 'M' || bin[1] != 'Z') {
        res.message = L"Обновление: файл повреждён, пропущено";
        return res;
    }
    res.file = exe + L".new";
    if (!WriteFileAll(res.file, bin)) {
        res.message = L"Обновление: нет прав на запись в папку программы";
        return res;
    }
    res.found = true;
    res.message = L"Скачана сборка " + std::to_wstring(r.build);
    return res;
}
