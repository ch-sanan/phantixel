// The password vault: encrypts passwords and hides them in a picture.
//
// What is hidden, in this order (all of it looks like random bits to anyone without the password):
//   16 bytes   the salt, at places that anyone can work out
//   16 bytes   the save number, which is random and new for every save
//   20 bytes   how long the rest is, encrypted
//   the rest   the passwords, encrypted
// Everything after the salt goes to places that depend on the password. There is no marker to search for.
//
// A vault keeps its salt until the master password changes, so it stays in the same places. With new places for every
// save, a vault that is used a lot would slowly spread over the whole picture.
#ifndef PHANTIXEL_VAULT_H
#define PHANTIXEL_VAULT_H

#include "cover.h"
#include "crypto.h"
#include <unordered_map>

// OWASP asks for at least 600,000 rounds of PBKDF2 with SHA-256
static const unsigned ROUNDS = 1000000;

struct Entry {
    std::string name, user, password, note;
};

class Vault {
public:
    std::vector<Entry> entries;

    ~Vault() {
        for (Entry& e : entries) wipe(e.name), wipe(e.user), wipe(e.password), wipe(e.note);
    }

    // Every text is stored with its length in front, so passwords may contain any character
    Bytes pack() const {
        Bytes out;
        putNumber(out, entries.size());
        for (const Entry& e : entries)
            for (const std::string* s : {&e.name, &e.user, &e.password, &e.note}) {
                putNumber(out, s->size());
                out.insert(out.end(), s->begin(), s->end());
            }
        return out;
    }

    // Returns false if this isn't a list of passwords
    bool unpack(const Bytes& d) {
        entries.clear();
        size_t next = 4;
        for (size_t left = be32(d, 0); left; left--) {
            Entry e;
            for (std::string* s : {&e.name, &e.user, &e.password, &e.note}) {
                const size_t length = be32(d, next);
                next += 4;
                if (next > d.size() || length > d.size() - next) return false;
                s->assign(d.begin() + next, d.begin() + next + length);
                next += length;
            }
            entries.push_back(e);
        }
        return true;
    }

private:
    static void putNumber(Bytes& out, size_t v) {
        for (int shift = 24; shift >= 0; shift -= 8) out.push_back((Byte)(v >> shift));
    }
};

// Walks through the places of a picture in a random-looking order that depends on a key, and never visits one twice
class HiddenPath {
public:
    HiddenPath(size_t places, const Bytes& key) : count(places), used(0), latest(0), numbers(new KeyedNumbers(key)) {}

    void followKey(const Bytes& key) { numbers.reset(new KeyedNumbers(key)); }
    size_t left() const { return count - used; }

    // This is how you deal cards from a shuffled pack. Only the cards that moved are remembered, because the pack can
    // have 100 million of them.
    size_t next() {
        if (!left()) throw std::runtime_error("the picture is too small");
        latest = numbers->get();
        const size_t pick = used + (size_t)(latest % left()), place = cardAt(pick), top = cardAt(used);
        moved[pick] = top;
        moved.erase(used++);
        return place;
    }

    // Which kind of pairs the latest place uses, see Cover::setBit
    bool otherPairs() const { return latest >> 63; }

private:
    size_t count, used;
    uint64_t latest;
    std::unique_ptr<KeyedNumbers> numbers;
    std::unordered_map<size_t, size_t> moved;

    size_t cardAt(size_t i) const {
        const std::unordered_map<size_t, size_t>::const_iterator m = moved.find(i);
        return m == moved.end() ? i : m->second;
    }
};

// One slow step turns the password into the main key. Quick steps turn that into a key for each job.
class MainKey {
public:
    MainKey(const std::string& password, const Bytes& salt, unsigned rounds) : key(stretchPassword(password, salt, rounds)) {}
    ~MainKey() { wipe(key); }

    Bytes forPlaces() const { return forJob("Phantixel vault 1, places", Bytes()); }
    Bytes forContents(const Bytes& saveNumber) const { return forJob("Phantixel vault 1, contents", saveNumber); }

private:
    Bytes key;

    Bytes forJob(const std::string& job, const Bytes& extra) const {
        Bytes name(job.begin(), job.end());
        name.insert(name.end(), extra.begin(), extra.end());
        return stretchPassword(key, name, 1);
    }
};

static const size_t SALT_SIZE = 16, SAVE_SIZE = 16, LENGTH_SIZE = 4 + SEAL_SIZE;
static const size_t STEP = 256;     // contents are filled up to a multiple of this, so their size says little about them

inline Bytes publicKey() { return Bytes(KEY_SIZE); }

// How many bytes of passwords fit. Only 1 place in 10 is used, because more would start to show up in tests.
inline size_t roomIn(const Cover& c) {
    const size_t bytes = c.places() / 10 / 8, around = SALT_SIZE + SAVE_SIZE + LENGTH_SIZE + SEAL_SIZE;
    return bytes < around ? 0 : (bytes - around) / STEP * STEP;
}

inline void hideBytes(Cover& c, HiddenPath& path, const Bytes& d) {
    for (size_t i = 0; i < d.size() * 8; i++) {
        const size_t place = path.next();
        c.setBit(place, d[i / 8] >> (7 - i % 8) & 1, path.otherPairs());
    }
}

inline Bytes findBytes(const Cover& c, HiddenPath& path, size_t size) {
    Bytes d(size);
    for (size_t i = 0; i < size * 8; i++) d[i / 8] = (Byte)(d[i / 8] << 1 | c.bit(path.next()));
    return d;
}

inline Bytes newSalt() { return secureRandom(SALT_SIZE); }

// The salt of the vault in this picture. If there is no vault, these are just some of the picture's own bits.
inline Bytes saltIn(const Cover& c) {
    HiddenPath path(c.places(), publicKey());
    return findBytes(c, path, SALT_SIZE);
}

// Use newSalt() for a new vault or a new password, and saltIn() to save the same vault again.
// The save number gives every save its own key. That is why the numbers 0 and 1 below never meet the same key twice.
inline void hideVault(Cover& c, const Vault& v, const std::string& password, const Bytes& salt, unsigned rounds = ROUNDS) {
    Bytes contents = v.pack();
    contents.resize((contents.size() + STEP - 1) / STEP * STEP);
    if (contents.size() > roomIn(c)) {
        wipe(contents);
        throw std::runtime_error("there is no room for more in this picture. Use a larger one");
    }
    const MainKey main(password, salt, rounds);
    const Bytes saveNumber = secureRandom(SAVE_SIZE);
    Bytes key = main.forContents(saveNumber), length;
    const Bytes sealed = encrypt(key, 1, contents);
    wipe(contents);
    for (int shift = 24; shift >= 0; shift -= 8) length.push_back((Byte)(sealed.size() >> shift));

    HiddenPath path(c.places(), publicKey());
    hideBytes(c, path, salt);
    path.followKey(main.forPlaces());
    hideBytes(c, path, saveNumber);
    hideBytes(c, path, encrypt(key, 0, length));
    hideBytes(c, path, sealed);
    wipe(key);
}

enum Opened {
    OPENED,
    NOT_OPENED,     // the password is wrong, or there is no vault. Nobody can tell which.
    DAMAGED_VAULT   // the password is right, but the picture was changed
};

inline Opened openVault(const Cover& c, const std::string& password, Vault& v, unsigned rounds = ROUNDS) {
    if (c.places() < (SALT_SIZE + SAVE_SIZE + LENGTH_SIZE) * 8) return NOT_OPENED;
    const MainKey main(password, saltIn(c), rounds);
    // The first version of Phantixel's vault had no save number. Those vaults still open, and get one when they are saved.
    for (size_t saveSize : {SAVE_SIZE, (size_t)0}) {
        HiddenPath path(c.places(), publicKey());
        findBytes(c, path, SALT_SIZE);
        path.followKey(main.forPlaces());
        Bytes key = main.forContents(findBytes(c, path, saveSize)), length, contents;
        if (decrypt(key, 0, findBytes(c, path, LENGTH_SIZE), length)) {
            const size_t size = be32(length, 0);
            const bool ok = size <= path.left() / 8 && decrypt(key, 1, findBytes(c, path, size), contents) && v.unpack(contents);
            wipe(key), wipe(contents);
            return ok ? OPENED : DAMAGED_VAULT;
        }
        wipe(key);
    }
    return NOT_OPENED;
}

#endif
