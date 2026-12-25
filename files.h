// Opening and saving files, and walking through folders.
// This is the only part of Phantixel that differs between Windows and Linux.
#ifndef PHANTIXEL_FILES_H
#define PHANTIXEL_FILES_H

#include "bytes.h"
#include <cstdio>
#include <iostream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0600     // Windows Vista or later
#include <windows.h>
#include <shellapi.h>
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#else
#include <climits>
#include <cstdlib>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>
#endif

inline bool endsInSlash(const std::string& path) { return !path.empty() && (path.back() == '\\' || path.back() == '/'); }

enum PathKind { NOTHING_THERE, A_FILE, A_FOLDER };

struct FileList {
    std::vector<std::string> files;
    std::vector<std::string> unreadable;    // folders that would not open
    size_t onlineOnly;                      // files that exist only in the cloud
    FileList() : onlineOnly(0) {}
};

#ifdef _WIN32

// Windows stores names as UTF-16. The rest of Phantixel uses UTF-8, so file names in any language work.
inline std::wstring wide(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), NULL, 0);
    std::wstring w(n, L'\0');
    if (n) MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

inline std::string narrow(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), NULL, 0, NULL, NULL);
    std::string s(n, '\0');
    if (n) WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, NULL, NULL);
    return s;
}

inline std::vector<std::string> arguments(int, char**) {
    std::vector<std::string> list;
    int n = 0;
    LPWSTR* words = CommandLineToArgvW(GetCommandLineW(), &n);
    for (int i = 1; words && i < n; i++) {
        list.push_back(narrow(words[i]));
        // "C:\My Pictures\" arrives with a quote at the end, because Windows reads \" as a quote that belongs to the name
        list.back().erase(std::remove(list.back().begin(), list.back().end(), '"'), list.back().end());
    }
    if (words) LocalFree(words);
    return list;
}

static const char SLASH = '\\';

inline FILE* openFile(const std::string& path) { return _wfopen(wide(path).c_str(), L"rb"); }

// Fails if the file already exists, so nothing can be overwritten
inline FILE* createFile(const std::string& path) {
    int f = _wopen(wide(path).c_str(), _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY, _S_IREAD | _S_IWRITE);
    return f < 0 ? NULL : _fdopen(f, "wb");
}

inline void removeFile(const std::string& path) { _wremove(wide(path).c_str()); }

// Makes sure the file is really on the disk, and not only on its way there
inline bool finishWriting(FILE* f) { return std::fflush(f) == 0 && _commit(_fileno(f)) == 0; }

// Puts a file in the place of another in one step, so there is never a moment without a complete file
inline bool moveOver(const std::string& from, const std::string& to) {
    return MoveFileExW(wide(from).c_str(), wide(to).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

inline bool makeFolder(const std::string& path) { return CreateDirectoryW(wide(path).c_str(), NULL) != 0; }

// Turns a short path such as "." into the whole one
inline std::string fullPath(const std::string& path) {
    std::vector<wchar_t> full(32768);
    DWORD n = GetFullPathNameW(wide(path).c_str(), (DWORD)full.size(), &full[0], NULL);
    return n && n < full.size() ? narrow(std::wstring(&full[0], n)) : path;
}

// False when the output goes to a file or another program
inline bool isConsole(FILE* f) { return _isatty(_fileno(f)) != 0; }

// True if the window closes when Phantixel ends, because it was double-clicked or had a file dropped on it
inline bool ownsWindow() {
    DWORD programs[2];
    return GetConsoleProcessList(programs, 2) == 1;
}

inline void showTyping(bool visible) {
    DWORD mode;
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    if (GetConsoleMode(in, &mode)) SetConsoleMode(in, visible ? mode | ENABLE_ECHO_INPUT : mode & ~(DWORD)ENABLE_ECHO_INPUT);
}

// Runs when the user presses Ctrl+C, so that a hidden password prompt doesn't leave the window without visible typing
inline BOOL WINAPI showTypingAgain(DWORD) {
    showTyping(true);
    return FALSE;
}

// Reads what the user types. Returns false when there is no more input. Passwords are read with `visible` off.
inline bool readLine(std::string& line, bool visible = true) {
    line.clear();
    DWORD mode, n = 0;
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    if (GetConsoleMode(in, &mode)) {        // typed by a person, in any language
        std::vector<wchar_t> text(4096);
        if (!visible) {
            SetConsoleCtrlHandler(showTypingAgain, TRUE);
            showTyping(false);
        }
        const bool ok = ReadConsoleW(in, &text[0], (DWORD)text.size(), &n, NULL) != 0;
        if (!visible) {
            showTyping(true);
            SetConsoleCtrlHandler(showTypingAgain, FALSE);
            std::cout << std::endl;
        }
        const wchar_t END_OF_INPUT = 26;    // Ctrl+Z
        if (!ok || !n || text[0] == END_OF_INPUT) return false;
        line = narrow(std::wstring(&text[0], n));
        wipe(text);
    } else if (!std::getline(std::cin, line)) return false;
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
    return true;
}

// Empties the window, including what was scrolled away
inline void clearScreen() {
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO screen;
    if (!GetConsoleScreenBufferInfo(out, &screen)) return;
    const DWORD all = (DWORD)screen.dwSize.X * screen.dwSize.Y;
    const COORD start = {0, 0};
    DWORD done;
    std::cout << std::flush;
    FillConsoleOutputCharacterW(out, L' ', all, start, &done);
    FillConsoleOutputAttribute(out, screen.wAttributes, all, start, &done);
    SetConsoleCursorPosition(out, start);
}

inline PathKind kindOf(const std::string& path) {
    DWORD a = GetFileAttributesW(wide(path).c_str());
    if (a == INVALID_FILE_ATTRIBUTES) return NOTHING_THERE;
    return a & FILE_ATTRIBUTE_DIRECTORY ? A_FOLDER : A_FILE;
}

inline void listFolder(const std::string& folder, FileList& list) {
    const std::string inside = endsInSlash(folder) ? folder : folder + "\\";
    const DWORD ONLINE_ONLY = 0x400000;             // opening the file would make OneDrive download it
    const DWORD JUNCTION = 0xA0000003, SYMLINK = 0xA000000C;
    WIN32_FIND_DATAW item;
    HANDLE search = FindFirstFileW(wide(inside + "*").c_str(), &item);
    if (search == INVALID_HANDLE_VALUE) {
        list.unreadable.push_back(folder);
        return;
    }
    do {
        std::string name = narrow(item.cFileName), path = inside + name;
        if (name == "." || name == "..") continue;
        // Links are skipped because following them could go round in circles for ever
        if (item.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT
            && (item.dwReserved0 == JUNCTION || item.dwReserved0 == SYMLINK)) continue;
        if (item.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) listFolder(path, list);
        else if (item.dwFileAttributes & ONLINE_ONLY) list.onlineOnly++;
        else list.files.push_back(path);
    } while (FindNextFileW(search, &item));
    FindClose(search);
}

// Lets the console show file names in any language, and puts the old setting back at the end
class ConsoleText {
public:
    ConsoleText() : before(GetConsoleOutputCP()) { SetConsoleOutputCP(CP_UTF8); }
    ~ConsoleText() { SetConsoleOutputCP(before); }
private:
    UINT before;
};

#else

inline std::vector<std::string> arguments(int argc, char** argv) {
    return std::vector<std::string>(argv + std::min(argc, 1), argv + argc);
}

static const char SLASH = '/';

inline FILE* openFile(const std::string& path) { return std::fopen(path.c_str(), "rb"); }

// Fails if the file already exists, so nothing can be overwritten
inline FILE* createFile(const std::string& path) {
    int f = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0644);
    return f < 0 ? NULL : fdopen(f, "wb");
}

inline void removeFile(const std::string& path) { std::remove(path.c_str()); }
inline bool finishWriting(FILE* f) { return std::fflush(f) == 0 && fsync(fileno(f)) == 0; }
inline bool moveOver(const std::string& from, const std::string& to) { return std::rename(from.c_str(), to.c_str()) == 0; }
inline bool makeFolder(const std::string& path) { return mkdir(path.c_str(), 0755) == 0; }

// Turns a short path such as "." into the whole one
inline std::string fullPath(const std::string& path) {
    char full[PATH_MAX];
    return realpath(path.c_str(), full) ? full : path;
}

inline bool isConsole(FILE* f) { return isatty(fileno(f)) != 0; }
inline bool ownsWindow() { return false; }

inline void showTyping(bool visible) {
    termios mode;
    if (tcgetattr(0, &mode)) return;
    mode.c_lflag = visible ? mode.c_lflag | ECHO : mode.c_lflag & ~(tcflag_t)ECHO;
    tcsetattr(0, TCSANOW, &mode);
}

inline bool readLine(std::string& line, bool visible = true) {
    if (!visible) showTyping(false);
    const bool ok = !std::getline(std::cin, line).fail();
    if (!visible) {
        showTyping(true);
        if (isatty(0)) std::cout << std::endl;
    }
    return ok;
}

inline void clearScreen() {
    if (isatty(1)) std::cout << "\x1B[3J\x1B[2J\x1B[H" << std::flush;
}

inline PathKind kindOf(const std::string& path) {
    struct stat s;
    if (stat(path.c_str(), &s) != 0) return NOTHING_THERE;
    return S_ISDIR(s.st_mode) ? A_FOLDER : A_FILE;
}

inline void listFolder(const std::string& folder, FileList& list) {
    const std::string inside = !folder.empty() && folder.back() == '/' ? folder : folder + "/";
    DIR* dir = opendir(folder.c_str());
    if (!dir) {
        list.unreadable.push_back(folder);
        return;
    }
    while (dirent* item = readdir(dir)) {
        std::string name = item->d_name, path = inside + name;
        struct stat s;
        if (name == "." || name == ".." || lstat(path.c_str(), &s) != 0) continue;
        if (S_ISDIR(s.st_mode)) listFolder(path, list);
        else if (S_ISREG(s.st_mode)) list.files.push_back(path);    // links and devices are skipped
    }
    closedir(dir);
}

class ConsoleText {
public:
    ConsoleText() {}
};

#endif

// Reads the file, stopping after `most` bytes
inline bool readFile(const std::string& path, Bytes& out, size_t most) {
    out.clear();
    FILE* f = openFile(path);
    if (!f) return false;
    Byte block[65536];
    while (out.size() < most) {
        size_t n = std::fread(block, 1, std::min(sizeof block, most - out.size()), f);
        if (n == 0) break;
        out.insert(out.end(), block, block + n);
    }
    bool ok = !std::ferror(f);
    std::fclose(f);
    return ok;
}

// Saves a new file. If the disk fills up halfway, no broken file is left behind.
inline bool writeNewFile(const std::string& path, const Bytes& d) {
    FILE* f = createFile(path);
    if (!f) return false;
    bool ok = std::fwrite(d.data(), 1, d.size(), f) == d.size() && finishWriting(f);
    ok = std::fclose(f) == 0 && ok;
    if (!ok) removeFile(path);
    return ok;
}

inline std::string withoutEnding(const std::string& path) {
    size_t dot = path.find_last_of("./\\");
    return dot == std::string::npos || path[dot] != '.' ? path : path.substr(0, dot);
}

// Adds a number to the name if there already is such a file. Returns the path, or "" if it can't be saved.
inline std::string saveCopy(const std::string& name, const std::string& ending, const Bytes& d) {
    for (size_t n = 1; n < 1000; n++) {
        std::string path = name + (n > 1 ? "-" + number(n) : "") + ending;
        if (kindOf(path) == NOTHING_THERE) return writeNewFile(path, d) ? path : "";
    }
    return "";
}

// Replaces the contents of a file, but only if they still are `before`. If anything goes wrong on the way, the old file
// stays as it was. Returns the reason, or "" if all went well.
inline std::string replaceFile(const std::string& path, const Bytes& before, const Bytes& d) {
    // Only one window at a time can create this file, so two of them can't save at the same moment
    const std::string fresh = path + ".new";
    if (kindOf(fresh) != NOTHING_THERE) return "another window is saving this picture. If that isn't so, delete " + fresh + " and try again";
    if (!writeNewFile(fresh, d)) return "the new picture could not be written to this folder";
    Bytes now;
    const bool same = readFile(path, now, before.size() + 1) && now == before;
    if (same && moveOver(fresh, path)) return "";
    removeFile(fresh);
    return same ? "the picture could not be replaced. Is it read-only?"
                : "the picture was changed by another program. Close this vault and open it again";
}

#endif
