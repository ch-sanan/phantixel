// Real encryption for the vault. Windows does all of the maths, with the same code that protects its own secrets.
// Nothing here is home-made, because home-made encryption is nearly always broken.
//
//   PBKDF2 with SHA-256   turns a password into a key, slowly on purpose
//   AES-256-GCM           encrypts, and notices if even one bit was changed afterwards
#ifndef PHANTIXEL_CRYPTO_H
#define PHANTIXEL_CRYPTO_H

#include "files.h"
#include <cstdint>
#include <stdexcept>

static const size_t KEY_SIZE = 32;      // 256 bits
static const size_t SEAL_SIZE = 16;     // AES-GCM adds this many bytes, which prove that nothing was changed

#ifdef _WIN32

// This compiler doesn't come with the header for Windows' encryption functions, so they are looked up by name
class WindowsCrypto {
public:
    typedef LONG(WINAPI* OpenMethod)(void** method, LPCWSTR name, LPCWSTR provider, ULONG flags);
    typedef LONG(WINAPI* SetOption)(void* method, LPCWSTR name, const UCHAR* value, ULONG size, ULONG flags);
    typedef LONG(WINAPI* MakeKey)(void* method, void** key, UCHAR* object, ULONG objectSize, const UCHAR* secret, ULONG size, ULONG flags);
    typedef LONG(WINAPI* Crypt)(void* key, const UCHAR* in, ULONG inSize, void* info, UCHAR* iv, ULONG ivSize, UCHAR* out, ULONG outSize,
                                ULONG* done, ULONG flags);
    typedef LONG(WINAPI* DropKey)(void* key);
    typedef LONG(WINAPI* Random)(void* method, UCHAR* out, ULONG size, ULONG flags);
    typedef LONG(WINAPI* Stretch)(void* method, const UCHAR* password, ULONG passwordSize, const UCHAR* salt, ULONG saltSize, ULONGLONG rounds,
                                  UCHAR* out, ULONG size, ULONG flags);
    SetOption setOption;
    MakeKey makeKey;
    Crypt encrypt, decrypt;
    DropKey dropKey;
    Random random;
    Stretch stretch;
    void *aes, *sha;

    static const WindowsCrypto& get() {
        static const WindowsCrypto one;
        return one;
    }

    static void check(LONG status) {
        if (status < 0) throw std::runtime_error("Windows could not do the encryption");
    }

private:
    WindowsCrypto() {
        // Only the copy in the Windows folder will do. A fake one next to phantixel.exe could steal passwords.
        const DWORD SYSTEM_FOLDER_ONLY = 0x800;
        HMODULE library = LoadLibraryExW(L"bcrypt.dll", NULL, SYSTEM_FOLDER_ONLY);
        OpenMethod openMethod;
        find(library, "BCryptOpenAlgorithmProvider", openMethod);
        find(library, "BCryptSetProperty", setOption);
        find(library, "BCryptGenerateSymmetricKey", makeKey);
        find(library, "BCryptEncrypt", encrypt);
        find(library, "BCryptDecrypt", decrypt);
        find(library, "BCryptDestroyKey", dropKey);
        find(library, "BCryptGenRandom", random);
        find(library, "BCryptDeriveKeyPBKDF2", stretch);
        const ULONG WITH_KEY = 8;       // HMAC, the kind of SHA-256 that takes a key
        check(openMethod(&sha, L"SHA256", NULL, WITH_KEY));
        check(openMethod(&aes, L"AES", NULL, 0));
        const wchar_t gcm[] = L"ChainingModeGCM";
        check(setOption(aes, L"ChainingMode", (const UCHAR*)gcm, sizeof gcm, 0));
    }

    template <class Function> static void find(HMODULE library, const char* name, Function& f) {
        f = library ? (Function)GetProcAddress(library, name) : nullptr;
        if (!f) throw std::runtime_error("the vault needs Windows 7 or later");
    }
};

// Random bytes that nobody can predict, unlike those from rand()
inline Bytes secureRandom(size_t n) {
    const ULONG WINDOWS_CHOOSES = 2;
    Bytes b(n);
    WindowsCrypto::check(WindowsCrypto::get().random(NULL, b.data(), (ULONG)n, WINDOWS_CHOOSES));
    return b;
}

// Turns a password into a key. More rounds make every guess slower for an attacker. The salt is random, and makes
// equal passwords give different keys, so nobody can prepare a list of keys in advance.
template <class Container> Bytes stretchPassword(const Container& password, const Bytes& salt, unsigned rounds) {
    const WindowsCrypto& w = WindowsCrypto::get();
    Bytes key(KEY_SIZE);
    WindowsCrypto::check(w.stretch(w.sha, (const UCHAR*)password.data(), (ULONG)password.size(), salt.data(), (ULONG)salt.size(), rounds,
                                   key.data(), (ULONG)key.size(), 0));
    return key;
}

// Encrypts or decrypts with AES-256-GCM. Returns false if the data was changed or the key is wrong.
// Never encrypt two different things with the same key and the same number.
inline bool aesGcm(bool encrypting, const Bytes& key, unsigned number, const Bytes& in, Bytes& out) {
    struct Info {                       // laid out the way Windows expects it
        ULONG size, version;
        UCHAR* number;
        ULONG numberSize;
        UCHAR* extra;
        ULONG extraSize;
        UCHAR* seal;
        ULONG sealSize;
        UCHAR* unused;
        ULONG unusedSize, extraTotal;
        ULONGLONG dataTotal;
        ULONG flags;
    };
    if (!encrypting && in.size() < SEAL_SIZE) return false;
    const size_t size = encrypting ? in.size() : in.size() - SEAL_SIZE;
    Bytes numberBytes(12), seal(SEAL_SIZE);
    for (int i = 0; i < 4; i++) numberBytes[11 - i] = (Byte)(number >> 8 * i);
    if (!encrypting) std::copy(in.begin() + size, in.end(), seal.begin());
    out.assign(size, 0);

    Info info = Info();
    info.size = sizeof info;
    info.version = 1;
    info.number = numberBytes.data();
    info.numberSize = (ULONG)numberBytes.size();
    info.seal = seal.data();
    info.sealSize = (ULONG)seal.size();

    const WindowsCrypto& w = WindowsCrypto::get();
    void* handle = NULL;
    WindowsCrypto::check(w.makeKey(w.aes, &handle, NULL, 0, key.data(), (ULONG)key.size(), 0));
    ULONG done = 0;
    const LONG status = (encrypting ? w.encrypt : w.decrypt)(handle, in.data(), (ULONG)size, &info, NULL, 0, out.data(), (ULONG)size, &done, 0);
    w.dropKey(handle);
    const LONG WAS_CHANGED = (LONG)0xC000A002;
    if (!encrypting && status == WAS_CHANGED) {
        wipe(out);
        return false;
    }
    WindowsCrypto::check(status);
    if (encrypting) out.insert(out.end(), seal.begin(), seal.end());
    return true;
}

#else

inline std::runtime_error noCrypto() { return std::runtime_error("the vault only works on Windows, because it uses the encryption built into Windows"); }
inline Bytes secureRandom(size_t) { throw noCrypto(); }
template <class Container> Bytes stretchPassword(const Container&, const Bytes&, unsigned) { throw noCrypto(); }
inline bool aesGcm(bool, const Bytes&, unsigned, const Bytes&, Bytes&) { throw noCrypto(); }

#endif

inline Bytes encrypt(const Bytes& key, unsigned number, const Bytes& data) {
    Bytes out;
    aesGcm(true, key, number, data, out);
    return out;
}

inline bool decrypt(const Bytes& key, unsigned number, const Bytes& sealed, Bytes& data) { return aesGcm(false, key, number, sealed, data); }

// Numbers that look random, but always come out the same for the same key
class KeyedNumbers {
public:
    explicit KeyedNumbers(const Bytes& k) : key(k), chunk(0), next(0) {}
    ~KeyedNumbers() { wipe(key), wipe(ready); }

    uint64_t get() {
        if (next == ready.size()) {
            ready = encrypt(key, chunk++, Bytes(4096));     // encrypted zeros can't be told from random bytes
            ready.resize(4096);
            next = 0;
        }
        uint64_t v = 0;
        for (int i = 0; i < 8; i++) v = v << 8 | ready[next++];
        return v;
    }

private:
    Bytes key, ready;
    unsigned chunk;
    size_t next;
};

#endif
