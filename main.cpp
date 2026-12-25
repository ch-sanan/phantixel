// Phantixel: hunts the data hiding inside PNG, JPG, BMP and GIF pictures, saves copies without it, and keeps passwords
// in pictures of your own.
//
// Build:  g++ -O2 -static main.cpp -o phantixel.exe
// Use:    phantixel <picture or folder> [more pictures or folders] [--clean] [--all]
//         phantixel --new-vault <picture>
//         phantixel --vault <picture>

#include "files.h"
#include "scanner.h"
#include "vault_menu.h"
#include <iostream>

static const size_t LARGEST_FILE = 200000000;

static const char* TITLE = "PHANTIXEL  hunts the data hiding inside your pictures\n";

static const char* USAGE =
    "\n"
    "Use:  phantixel <picture or folder> [more pictures or folders] [--clean] [--all]\n"
    "\n"
    "  A picture gets a full report. For a folder, only pictures with MEDIUM or HIGH risk are listed.\n"
    "  --clean  save copies without hidden data. photo.png becomes photo-clean.png, and the pictures in the\n"
    "           folder Holiday go to a new folder, Holiday-clean. The originals are never changed\n"
    "  --all    list every picture in the folder, with full reports\n"
    "\n"
    "Password vault:\n"
    "  phantixel --new-vault <picture>   encrypt passwords and hide them in a copy of a PNG, JPG or BMP\n"
    "  phantixel --vault <picture>       open that vault, to see or change the passwords\n"
    "\n"
    "The exit code is 0 if nothing suspicious was found, 1 if something was, and 2 if a picture or folder could not be opened.\n"
    "With --clean it is 0 if every picture was cleaned, and 2 if one could not be.\n";

struct Totals {
    size_t high, medium, low, none, cleaned, otherKinds, failed, locked;
    size_t checked() const { return high + medium + low + none; }
};

// On Linux a file name can contain codes that control the terminal, so those are not shown
static std::string shown(std::string path) {
    for (char& c : path)
        if ((unsigned char)c < 32 || c == 127) c = '?';
    return path;
}

// Large folders show how far along they are. That line is wiped before anything else is printed.
static bool progressShown = false;

static void showProgress(size_t done, size_t total) {
    std::cerr << "\r  " << done << " of " << total << " files looked at " << std::flush;
    progressShown = true;
}

static void clearProgress() {
    if (progressShown) std::cerr << "\r" << std::string(60, ' ') << "\r" << std::flush;
    progressShown = false;
}

static std::string riskText(const Report& r) {
    return r.level() + (r.score() ? " (" + number(r.score()) + " out of 100)" : "");
}

static void printReport(const std::string& path, const Report& r, bool full) {
    clearProgress();
    std::cout << "\n" << shown(path) << "\n  Risk: " << riskText(r) << "\n";
    std::vector<Finding> findings = r.findings();
    std::stable_sort(findings.begin(), findings.end(), [](const Finding& a, const Finding& b) { return a.risk > b.risk; });
    for (const Finding& f : findings) std::cout << "  " << (f.risk >= 40 ? "!" : "-") << " " << f.text << "\n";
    if (r.leftOut()) std::cout << "  ... and " << r.leftOut() << " more findings, none of them more serious\n";
    if (!full) return;
    for (const std::string& n : r.notes()) std::cout << "  - " << n << "\n";
    for (const std::string& g : r.gaps()) std::cout << "  Not checked: " << g << "\n";
}

static void fail(const std::string& path, const std::string& why, Totals& t) {
    clearProgress();
    std::cout << "\n" << shown(path) << "\n  Failed: " << why << "\n";
    t.failed++;
}

// Loads the file if it looks like a picture. `single` is true when this one file was asked for by name.
static bool load(const std::string& path, bool single, Bytes& d, Totals& t) {
    if (!readFile(path, d, 32)) {
        if (single || !kindFromName(path).empty()) fail(path, "the file would not open", t);
        else t.locked++;
        return false;
    }
    if (!single && !mightBePicture(d, path)) return false;
    if (!readFile(path, d, LARGEST_FILE + 1)) fail(path, "the file would not open", t);
    else if (d.size() > LARGEST_FILE) fail(path, "it is larger than 200 MB", t);
    else return true;
    return false;
}

static void skipOtherKind(const std::string& path, bool single, Totals& t) {
    t.otherKinds++;
    if (single) std::cout << "\n" << shown(path) << "\n  Phantixel only works with PNG, JPG, BMP and GIF pictures\n";
}

static void scanFile(const std::string& path, bool single, bool all, Totals& t) {
    Bytes d;
    if (!load(path, single, d, t)) return;
    Report r;
    if (scan(d, path, r) != CHECKED) return skipOtherKind(path, single, t);
    int s = r.score();
    (s >= 70 ? t.high : s >= 40 ? t.medium : s ? t.low : t.none)++;
    if (single || all || r.suspicious()) printReport(path, r, single || all);
}

// Makes the folder that this file goes in, and the folders around it, if they aren't there yet
static void makeFolderFor(const std::string& path) {
    const size_t slash = path.find_last_of("/\\");
    if (slash == std::string::npos || slash == 0) return;
    const std::string folder = path.substr(0, slash);
    if (kindOf(folder) != NOTHING_THERE) return;
    makeFolderFor(folder);
    makeFolder(folder);
}

// `copyName` is where the copy goes, without the ending such as ".png"
static void cleanFile(const std::string& path, const std::string& copyName, bool single, bool all, Totals& t) {
    Bytes d;
    if (!load(path, single, d, t)) return;
    const std::string kind = kindFromContents(d), claimed = kindFromName(path);
    if (kind.empty()) {
        if (claimed.empty() || isOtherPicture(d)) return skipOtherKind(path, single, t);
        return fail(path, "it is named like a picture but isn't one", t);
    }
    Report before, after;
    const CleanResult result = makeCleanCopy(d, after);
    if (!result.problem.empty()) return fail(path, result.problem, t);

    // The copy gets the right ending if the original's was wrong
    std::string ending = kind == claimed ? path.substr(path.rfind('.')) : kind == "PNG" ? ".png" : kind == "JPG" ? ".jpg" : kind == "BMP" ? ".bmp" : ".gif";
    makeFolderFor(copyName);
    const std::string saved = saveCopy(copyName, ending, result.file);
    if (saved.empty()) return fail(path, "the copy could not be saved", t);
    t.cleaned++;
    if (!single && !all) return;

    scan(d, path, before);
    clearProgress();
    std::cout << "\n" << shown(path) << "\n  Risk before: " << riskText(before) << "\n";
    for (const std::string& s : result.leftOut) std::cout << "  - Left out: " << s << "\n";
    for (const std::string& s : result.changes) std::cout << "  - " << s << "\n";
    std::cout << "  Risk after: " << riskText(after) << "\n  Saved as " << shown(saved) << "\n";
}

static void printTotals(const Totals& t, const FileList& list, bool cleaning) {
    if (cleaning) std::cout << "\nCleaned " << t.cleaned << " picture(s). The originals were not changed\n";
    else
        std::cout << "\nChecked " << t.checked() << " picture(s)\n"
                  << "  HIGH risk      " << t.high << "\n"
                  << "  MEDIUM risk    " << t.medium << "\n"
                  << "  LOW risk       " << t.low << "\n"
                  << "  Nothing found  " << t.none << "\n";
    if (t.otherKinds) std::cout << "Skipped " << t.otherKinds << " picture(s) of a kind Phantixel doesn't know, such as WebP\n";
    if (list.onlineOnly) std::cout << "Skipped " << list.onlineOnly << " file(s) stored online only, to avoid downloading them\n";
    for (const std::string& f : list.unreadable) std::cout << "Could not open the folder " << shown(f) << "\n";
    if (t.locked) std::cout << "Could not open " << t.locked << " file(s) that are not named like pictures\n";
    if (t.failed) std::cout << "Failed on " << t.failed << " file(s), listed above\n";
}

// Finds a new name next to the folder for the clean copies, such as Holiday-clean
static std::string newFolderFor(const std::string& folder) {
    std::string whole = fullPath(folder);
    while (whole.size() > 3 && endsInSlash(whole)) whole.pop_back();
    if (endsInSlash(whole)) return "";      // a whole drive has nothing next to it
    for (size_t n = 1; n < 1000; n++) {
        std::string path = whole + "-clean" + (n > 1 ? "-" + number(n) : "");
        if (kindOf(path) == NOTHING_THERE) return path;
    }
    return "";
}

static Totals run(const std::vector<std::string>& targets, bool cleaning, bool all) {
    Totals t = {0, 0, 0, 0, 0, 0, 0, 0};
    FileList list;
    bool folder = false;
    const bool onScreen = isConsole(stderr);
    for (const std::string& target : targets) {
        const PathKind kind = kindOf(target);
        const std::string newFolder = cleaning && kind == A_FOLDER ? newFolderFor(target) : "";
        if (kind == NOTHING_THERE) fail(target, "there is no such file or folder", t);
        else if (cleaning && kind == A_FOLDER && newFolder.empty()) fail(target, "choose a folder instead of a whole drive", t);

        const size_t first = list.files.size();
        if (kind == A_FOLDER) listFolder(target, list), folder = true;
        else if (kind == A_FILE) list.files.push_back(target);
        const size_t cleanedBefore = t.cleaned;
        for (size_t i = first; i < list.files.size(); i++) {
            const std::string& path = list.files[i];
            if (kind == A_FOLDER && i % 50 == 0 && onScreen) showProgress(i, list.files.size());
            try {
                if (!cleaning) scanFile(path, kind == A_FILE, all, t);
                else if (kind == A_FILE) cleanFile(path, withoutEnding(path) + "-clean", true, all, t);
                else if (!newFolder.empty()) {
                    const std::string copy = newFolder + SLASH + path.substr(target.size() + !endsInSlash(target));
                    cleanFile(path, withoutEnding(copy), false, all, t);
                }
            } catch (const std::exception&) {
                fail(path, "there is not enough memory", t);
            }
        }
        clearProgress();
        if (t.cleaned > cleanedBefore && !newFolder.empty()) std::cout << "\nThe clean copies are in " << shown(newFolder) << "\n";
    }
    if (folder || targets.size() > 1) printTotals(t, list, cleaning);
    t.failed += list.unreadable.size();
    return t;
}

// Used when no picture was given on the command line. Returns "" when there is no answer.
static std::string askFor(const std::string& question) {
    std::string answer;
    std::cout << question << std::flush;
    readLine(answer);
    answer.erase(std::remove(answer.begin(), answer.end(), '"'), answer.end());     // added when a file is dragged in
    return answer;
}

static int runVault(const std::vector<std::string>& targets, bool create) {
    const std::string picture = targets.empty() ? askFor(create ? "\nPicture to hide the vault in: " : "\nPicture that holds the vault: ") : targets[0];
    if (picture.empty() || targets.size() > 1) {
        std::cout << "\nA vault needs one picture\n";
        return 2;
    }
    VaultMenu vault;
    return (create ? vault.create(picture) : vault.open(picture)) ? 0 : 2;
}

static int finish(bool ownWindow, int exitCode) {
    if (ownWindow) askFor("\nPress Enter to close.");
    return exitCode;
}

int main(int argc, char** argv) {
    ConsoleText console;
    const bool ownWindow = ownsWindow();
    std::vector<std::string> targets;
    bool all = false, cleaning = false, vault = false, newVault = false;
    for (const std::string& a : arguments(argc, argv)) {
        if (a == "--all") all = true;
        else if (a == "--clean") cleaning = true;
        else if (a == "--vault") vault = true;
        else if (a == "--new-vault") newVault = true;
        else if (a == "--help" || a == "-h") {
            std::cout << TITLE << USAGE;
            return 0;
        } else if (a.compare(0, 2, "--") == 0) {
            std::cerr << "Unknown option " << a << "\n" << USAGE;
            return 2;
        } else targets.push_back(a);
    }

    std::cout << TITLE;
    if (vault || newVault) return finish(ownWindow, runVault(targets, newVault));
    if (targets.empty()) {
        const std::string answer = askFor("\nType a picture or folder to scan, or type vault for the password vault: ");
        if (answer.empty()) {
            std::cout << USAGE;
            return 2;
        }
        if (answer == "vault") {
            const std::string which = askFor("Type o to open a vault, or n to make a new one: ");
            if (which == "o" || which == "n") return finish(ownWindow, runVault(targets, which == "n"));
            return finish(ownWindow, 2);
        }
        targets.push_back(answer);
    }

    const Totals t = run(targets, cleaning, all);
    if (ownWindow && !cleaning && t.checked()) {
        const std::string answer = askFor("\nType c and press Enter to save clean copies, or just press Enter to close: ");
        if (answer == "c" || answer == "C") {
            run(targets, true, all);
            finish(ownWindow, 0);
        }
    } else finish(ownWindow, 0);
    if (t.high + t.medium) return 1;
    return t.failed ? 2 : 0;
}
