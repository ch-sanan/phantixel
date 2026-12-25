// The questions and answers for making, opening and changing a vault.
#ifndef PHANTIXEL_VAULT_MENU_H
#define PHANTIXEL_VAULT_MENU_H

#include "scanner.h"
#include "vault.h"

class VaultMenu {
public:
    VaultMenu() : isOpen(false) {}
    ~VaultMenu() { wipe(password); }

    // Hides a new, empty vault in a copy of this picture. Returns false if that didn't work.
    bool create(const std::string& picture) {
        return run([&] {
            load(picture);
            if (!roomIn(*cover)) {
                const size_t needed = (SALT_SIZE + SAVE_SIZE + LENGTH_SIZE + SEAL_SIZE + STEP) * 8 * 10;
                throw std::runtime_error("this picture is too small. Use one that is about " + number(needed / (cover->places() + 1) + 1) + " times as large");
            }
            Report before;
            scan(file, picture, before);
            if (before.suspicious()) {
                std::cout << "\nThis picture may already hold hidden data, which would stay in the vault picture:\n  " << before.findings()[0].text
                          << "\nTo remove it first, use: phantixel --clean\n";
                if (!agrees("Use this picture anyway?")) return;
            }
            if (!cover->advice().empty()) std::cout << "\nNote: " << cover->advice() << "\n";

            std::cout << "\nChoose a master password. If you forget it, nobody can open the vault.\n"
                         "Use at least 15 characters. Four or five random words are strong and easy to remember.\n";
            chooseMasterPassword();
            const Bytes made = build(Vault(), newSalt());
            path = saveCopy(withoutEnding(picture) + "-vault", kindFromContents(made) == kindFromName(picture) ? endingOf(picture) : usualEnding(made), made);
            if (path.empty()) throw std::runtime_error("the vault picture could not be saved");
            file = made;
            std::cout << "\nSaved as " << path << "\nThe original picture was not changed.\n\n"
                      << "Editing, resizing, converting or cleaning the vault picture destroys the vault. So does sending it\n"
                         "through an app that makes pictures smaller, such as WhatsApp. Keep a second copy somewhere safe.\n";
            menu();
        });
    }

    // Opens the vault in this picture. Returns false if that didn't work.
    bool open(const std::string& picture) {
        return run([&] {
            load(picture);
            path = picture;
            for (int attempt = 0; attempt < 3; attempt++) {
                ask("\nMaster password: ", password, false);
                const Opened result = openVault(*cover, password, vault);
                if (result == OPENED) return menu();
                if (result == DAMAGED_VAULT) throw std::runtime_error("the password is right, but the vault is damaged. The picture was changed after it was saved");
                std::cout << "  That doesn't open anything. Either the password is wrong or this picture holds no vault\n";
            }
            throw std::runtime_error("the vault was not opened");
        });
    }

private:
    struct EndOfInput {};

    std::string path, password;
    Bytes file;                             // the picture as it is on the disk
    std::unique_ptr<Cover> cover;
    Vault vault;
    bool isOpen;

    template <class Work> bool run(Work work) {
        try {
            work();
            return true;
        } catch (const EndOfInput&) {
            std::cout << "\n";
            return isOpen;
        } catch (const std::bad_alloc&) {
            std::cout << "\n  Failed: there is not enough memory\n";
        } catch (const std::runtime_error& e) {
            std::cout << "\n  Failed: " << e.what() << "\n";
        }
        return false;
    }

    // ---------- Questions ----------

    static void ask(const std::string& question, std::string& answer, bool visible = true) {
        std::cout << question << std::flush;
        if (!readLine(answer, visible)) throw EndOfInput();
    }

    static bool agrees(const std::string& question) {
        std::string answer;
        ask(question + " (y/n): ", answer);
        return answer == "y" || answer == "Y";
    }

    static size_t length(const std::string& s) {        // in characters, because some take up several bytes
        size_t n = 0;
        for (unsigned char c : s) n += (c & 0xC0) != 0x80;
        return n;
    }

    // Returns what is wrong with a master password, or ""
    static std::string weakness(const std::string& s) {
        if (length(s) < 15) return "That has " + number(length(s)) + " characters. Use at least 15";
        std::string different = s;
        std::sort(different.begin(), different.end());
        different.erase(std::unique(different.begin(), different.end()), different.end());
        size_t steps = 0;                   // as in "abcdefg", "7654321" and "aaaaaaa"
        for (size_t i = 1; i < s.size(); i++) steps += std::abs(s[i] - s[i - 1]) <= 1;
        if (different.size() < 6 || steps * 2 > s.size()) return "That is too easy to guess, because it repeats itself or counts up or down";
        return "";
    }

    void chooseMasterPassword() {
        std::string first, second;
        while (true) {
            ask("\nMaster password: ", first, false);
            const std::string problem = weakness(first);
            if (!problem.empty()) {
                std::cout << "  " << problem << "\n";
                continue;
            }
            ask("The same again: ", second, false);
            if (first == second) break;
            std::cout << "  Those are not the same. Try again\n";
        }
        password = first;
        wipe(first);
        wipe(second);
    }

    // 20 characters, without the ones that look alike, such as l and 1. That is more than 10^34 possibilities.
    static std::string strongPassword() {
        static const std::string letters = "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789!#%+-=?";
        std::string made;
        while (made.size() < 20) {
            const Byte b = secureRandom(1)[0];
            if (b < 256 / letters.size() * letters.size()) made += letters[b % letters.size()];     // or some would be likelier
        }
        return made;
    }

    // ---------- The picture ----------

    static const ImageFormat& formatOf(const Bytes& d) {
        for (const auto& format : allFormats())
            if (format->matches(d)) return *format;
        throw std::runtime_error("this is not a PNG, JPG or BMP picture");
    }

    static std::string endingOf(const std::string& p) { return p.substr(withoutEnding(p).size()); }
    static std::string usualEnding(const Bytes& d) {
        const std::string kind = kindFromContents(d);
        return kind == "PNG" ? ".png" : kind == "JPG" ? ".jpg" : ".bmp";
    }

    void load(const std::string& picture) {
        if (kindOf(picture) != A_FILE) throw std::runtime_error("there is no such picture");
        const size_t most = 200000000;
        if (!readFile(picture, file, most + 1)) throw std::runtime_error("the picture would not open");
        if (file.size() > most) throw std::runtime_error("the picture is larger than 200 MB");
        cover = formatOf(file).openCover(file);
    }

    // Makes the picture that holds this vault, and opens it again to be sure that it works
    Bytes build(const Vault& v, const Bytes& salt) {
        std::cout << "\nSaving...\n";
        hideVault(*cover, v, password, salt);
        const Bytes made = cover->save();
        Vault check;
        if (openVault(*formatOf(made).openCover(made), password, check) != OPENED || check.pack() != v.pack())
            throw std::runtime_error("the new picture did not pass the check, so it was not saved");
        return made;
    }

    // Saves the changed vault. If that fails, the old one stays, both on the disk and on the screen.
    bool keep(const Vault& changed, bool newPassword = false) {
        try {
            const Bytes made = build(changed, newPassword ? newSalt() : saltIn(*cover));
            const std::string problem = replaceFile(path, file, made);
            if (!problem.empty()) throw std::runtime_error(problem);
            file = made;
            vault = changed;
            std::cout << "Saved.\n";
            return true;
        } catch (const std::runtime_error& e) {
            std::cout << "  Not saved: " << e.what() << "\n";
            return false;
        }
    }

    // ---------- The menu ----------

    void menu() {
        isOpen = true;
        while (true) {
            std::cout << "\n" << (vault.entries.empty() ? "The vault is empty" : "Passwords in this vault: " + number(vault.entries.size()))
                      << "\n  1  List them\n  2  Show one\n  3  Add one\n  4  Remove one\n  5  Change the master password\n  6  Close\n";
            std::string choice;
            ask("Choose 1 to 6: ", choice);
            if (choice == "1") list();
            else if (choice == "2") show();
            else if (choice == "3") add();
            else if (choice == "4") remove();
            else if (choice == "5") {
                std::string old = password;
                chooseMasterPassword();
                if (!keep(vault, true)) password = old;
                wipe(old);
            } else if (choice == "6") return;
            else std::cout << "  Type a number from 1 to 6\n";
        }
    }

    void list() const {
        std::cout << "\n";
        for (size_t i = 0; i < vault.entries.size(); i++) {
            const Entry& e = vault.entries[i];
            std::cout << "  " << i + 1 << "  " << e.name << (e.user.empty() ? "" : " (" + e.user + ")") << "\n";
        }
    }

    // Asks which entry is meant. Returns false if there is no such entry.
    bool pick(size_t& chosen) const {
        if (vault.entries.empty()) return false;
        list();
        std::string answer;
        ask("Which number? ", answer);
        for (chosen = 0; chosen < vault.entries.size(); chosen++)
            if (answer == number(chosen + 1)) return true;
        std::cout << "  There is no such number\n";
        return false;
    }

    void show() const {
        size_t i;
        if (!pick(i)) return;
        const Entry& e = vault.entries[i];
        std::cout << "\n  Name:      " << e.name << "\n  User name: " << e.user << "\n  Password:  " << e.password << "\n  Note:      " << e.note << "\n";
        std::string enter;
        ask("\nPress Enter to clear the screen: ", enter);
        clearScreen();
    }

    void add() {
        Entry e;
        ask("\nName, such as Gmail: ", e.name);
        if (e.name.empty()) return;
        ask("User name: ", e.user);
        while (true) {
            std::string again;
            ask("Password (leave empty to get a strong one): ", e.password, false);
            if (e.password.empty()) {
                e.password = strongPassword();
                std::cout << "  Made a strong password. Choose 2 in the menu to see it\n";
                break;
            }
            ask("The same again: ", again, false);
            if (again == e.password) break;
            std::cout << "  Those are not the same. Try again\n";
        }
        ask("Note (may be empty): ", e.note);

        Vault changed = vault;
        for (Entry& old : changed.entries)
            if (old.name == e.name && old.user == e.user) {
                if (!agrees("There already is a password for this name and user. Replace it?")) return;
                old = e;
                keep(changed);
                return;
            }
        changed.entries.push_back(e);
        keep(changed);
    }

    void remove() {
        size_t i;
        if (!pick(i) || !agrees("Remove " + vault.entries[i].name + " for good?")) return;
        Vault changed = vault;
        changed.entries.erase(changed.entries.begin() + i);
        keep(changed);
    }
};

#endif
