# Phantixel

**Phantixel hunts for data hidden inside PNG, JPG, BMP and GIF pictures.** It gives each picture a risk level, says why, and can save a clean copy without the hidden data.

It can also do the opposite: keep your passwords encrypted and hidden in a picture of your own.

It's a Windows command-line program written in C++, with no other libraries needed. It works offline and never sends anything over the internet.

**Author:** Sanan Chaudhary ([@ch-sanan](https://github.com/ch-sanan))

## Why it exists

These two pictures look the same. The one on the right carries a secret message in its pixels.

| `samples/clean.png` | `samples/message-in-pixels.png` |
|---|---|
| ![A clean picture](samples/clean.png) | ![The same picture with a hidden message](samples/message-in-pixels.png) |

```text
samples\message-in-pixels.png
  Risk: HIGH (95 out of 100)
  ! The lowest pixel bits spell out a message: "Meet me at the old bridge at noon"
```

Hiding data in ordinary files is called **steganography**. It can be used to smuggle out stolen data or to deliver harmful code, and you can't see it by looking at the picture.

Phantixel grew out of two earlier semester projects, PixelCrypt Vault (object-oriented programming) and Stego Password Vault (programming fundamentals). Those hide passwords in pictures, but without real encryption. Phantixel finds and removes them, along with programs, ZIP files, scripts and messages hidden by other tools.

## Contents

- [Download](#download)
- [Quick start](#quick-start)
- [Commands](#commands)
- [What it finds](#what-it-finds)
- [How it works](#how-it-works)
- [Specs](#specs)
- [Results in short](#results-in-short)
- [Limits](#limits)
- [Build it yourself](#build-it-yourself)
- [Repository layout](#repository-layout)
- [License](#license)

| Document | What's in it |
|---|---|
| [Usage guide](docs/USAGE.md) | Scanning, cleaning and the password vault, step by step |
| [How it works](docs/HOW-IT-WORKS.md) | The ideas and the design, with diagrams |
| [Results and limits](docs/RESULTS.md) | Every measurement, and what Phantixel can't do |

## Download

**Everything, including the sample pictures:**

```bash
git clone https://github.com/ch-sanan/phantixel.git
cd phantixel
```

Or choose **Code → Download ZIP** at the top of this page and unpack it.

**Only the program:** [phantixel.exe](https://github.com/ch-sanan/phantixel/raw/main/phantixel.exe) (2.5 MB). There is nothing to install.

Windows may show a warning the first time, because the program isn't signed by a known publisher. If you'd rather not run a downloaded program, [build it yourself](#build-it-yourself) from the source code.

## Quick start

Open a terminal in the `phantixel` folder:

```powershell
.\phantixel samples --all
```

This scans the 11 sample pictures and explains what it found in each one. Then make clean copies:

```powershell
.\phantixel samples --clean
```

The clean copies go to a new folder, `samples-clean`. Scan that folder, and nothing is found any more.

You can also double-click `phantixel.exe` and type a path, or drop a picture onto it.

## Commands

| Command | What it does |
|---|---|
| `phantixel photo.png` | Scans one picture and shows a full report |
| `phantixel C:\Users\me\Pictures` | Scans a folder and its subfolders, and lists only MEDIUM and HIGH risk |
| `phantixel C:\Users\me\Pictures --all` | The same, but lists every picture |
| `phantixel photo.png --clean` | Saves `photo-clean.png`, without hidden data |
| `phantixel C:\Users\me\Pictures --clean` | Saves clean copies in a new folder, `Pictures-clean` |
| `phantixel --new-vault photo.jpg` | Hides a new, empty password vault in a copy, `photo-vault.jpg` |
| `phantixel --vault photo-vault.jpg` | Opens that vault, to see or change the passwords |
| `phantixel --help` | Shows the help text |

In PowerShell, type `.\phantixel` when the program is in the current folder. The [usage guide](docs/USAGE.md) explains each command with real output.

| Level | Score | Meaning |
|---|---|---|
| HIGH | 70-100 | Something that normal pictures don't contain |
| MEDIUM | 40-69 | Worth looking at. It may have a harmless cause |
| LOW | 1-39 | A small oddity, such as padding or a second photo added by a phone |
| NONE FOUND | 0 | Nothing found by the tests that ran |

## What it finds

- **Files added to a picture:** ZIP archives, Windows programs, scripts, text, Base64 and encrypted data
- **Data in the wrong place:** after the end marker, between sections, behind the last pixel, or in comments
- **Messages in the lowest pixel bits,** including text scrambled with XOR
- **Signs of scattered, encrypted data,** using a statistical test called RS analysis
- **Files that aren't what their name says,** such as a text file named `.jpg`

## How it works

```mermaid
flowchart TB
    P["Picture"] --> T{"Which type is it<br/>really?"}
    T --> S["1. Check the<br/>file structure"]
    S --> M["2. Look for messages<br/>in the lowest bits"]
    M --> R["3. RS analysis"]
    R --> K["Risk level<br/>and reasons"]
    K -. "clean option" .-> C["Build a new picture<br/>from what you can see"]
    C --> V["Scan the copy<br/>before saving it"]
```

Cleaning doesn't try to cut the bad parts out. Phantixel reads the picture and writes a completely new file from it, so anything that isn't needed to show the picture stays behind. Security companies call this content disarm and reconstruction.

The vault encrypts your passwords with AES-256-GCM, using the encryption built into Windows. It then scatters the result over the picture, at places that depend on your master password.

There are more diagrams in [How it works](docs/HOW-IT-WORKS.md).

## Specs

| Item | Details |
|---|---|
| Language | C++11, about 20 small files, no other libraries |
| Runs on | Windows. The scanner and cleaner have Linux code that compiles, but it hasn't been run on Linux |
| Picture types | PNG, JPG, BMP, GIF (the vault: PNG, JPG and BMP) |
| Largest file | 200 MB |
| Hidden-message search | Up to 28 reading orders of the lowest bits |
| Encryption | AES-256-GCM |
| Password to key | PBKDF2 with SHA-256, 1,000,000 rounds |
| Exit codes | 0 nothing suspicious, 1 something suspicious, 2 a picture or folder could not be opened |
| Tests | 112 automatic checks |

## Results in short

| Test | Result |
|---|---|
| Files, scripts or text added to the end of a picture | 336 of 336 found |
| Files made by PixelCrypt Vault, all four types | 135 of 135 found |
| False alarms in 279 normal pictures that weren't used to set the limits | 4 (1.4%) |
| Hidden passwords still readable after cleaning | 0 of 300 |
| Vault changes noticed, one bit at a time | 7,776 of 7,776 |

Small messages and lightly scattered data are harder to find. [Results and limits](docs/RESULTS.md) has all the measurements, including the weak spots.

## Limits

- **"None found" is not proof.** Small amounts of scattered, encrypted data can't be told apart from normal noise.
- **JPG:** the scanner checks everything around the compressed image, but not inside it. The cleaner handles both.
- **The vault hasn't been checked by an outside expert.** For important accounts, an established password manager such as KeePass or Bitwarden is the safer choice.
- **If you forget the master password, the passwords are gone.** Editing, resizing or cleaning the vault picture also destroys the vault, so keep a second copy.

The full list is in [Results and limits](docs/RESULTS.md#limits).

## Build it yourself

You need a C++ compiler for Windows, such as [MinGW-w64](https://www.mingw-w64.org/). In the project folder:

```powershell
g++ -O2 -static main.cpp -o phantixel.exe
```

To run the automatic checks as well:

```powershell
g++ -O2 -static tests.cpp -o tests.exe
.\tests
```

It should end with `112 checks passed, 0 failed`.

If you set a C++ version, use `-std=gnu++11` or later. Plain `-std=c++11` hides Windows functions that Phantixel needs.

## Repository layout

```text
phantixel/
├── phantixel.exe       The program, ready to run
├── main.cpp            Reads the command line and prints the results
├── *.h                 The scanner, cleaner, vault and picture types
├── tests.cpp           112 automatic checks
├── samples/            11 pictures to try it on
├── LICENSE             MIT license
└── docs/
    ├── USAGE.md        How to use every feature
    ├── HOW-IT-WORKS.md Ideas, diagrams and the job of each source file
    └── RESULTS.md      Measurements and limits
```

The pictures in `samples` are computer-made and hold only invented data.

## License

Phantixel is released under the [MIT License](LICENSE). You may use, change and share it, as long as you keep the copyright notice. It comes without any warranty.
