# Usage guide

[Back to the main page](../README.md)

1. [Starting the program](#1-starting-the-program)
2. [Scanning](#2-scanning)
3. [Reading a report](#3-reading-a-report)
4. [Cleaning](#4-cleaning)
5. [Password vault](#5-password-vault)
6. [Using it in scripts](#6-using-it-in-scripts)
7. [Messages and what to do](#7-messages-and-what-to-do)

## 1. Starting the program

There are three ways:

- **Terminal:** open PowerShell in the folder with `phantixel.exe` and type a command. Write `.\phantixel` there, because PowerShell only runs programs from the current folder when you ask for it that way. In Command Prompt, `phantixel` is enough.
- **Double-click:** the program asks for a picture or folder. Type `vault` instead to use the password vault.
- **Drag and drop:** drop a picture or folder onto `phantixel.exe`.

When you start it by double-clicking or dropping, it offers to save clean copies after the scan. Type `c` and press Enter for that.

If a path contains spaces, put it in quotes:

```powershell
.\phantixel "C:\Users\me\My Pictures"
```

## 2. Scanning

```powershell
.\phantixel photo.png
.\phantixel C:\Users\me\Pictures
.\phantixel C:\Users\me\Pictures --all
.\phantixel photo.png holiday.jpg C:\Users\me\Downloads
```

- **One picture** always gets a full report.
- **A folder** is scanned with its subfolders. Only pictures with MEDIUM or HIGH risk are listed, followed by totals.
- **`--all`** lists every picture in the folder, with full reports.

Scanning never changes a picture. Files that OneDrive keeps online only are skipped, so nothing gets downloaded.

## 3. Reading a report

```text
samples\pixelcrypt-vault.png
  Risk: HIGH (100 out of 100)
  ! 77 bytes after the end of the picture (from byte 202869): a password store made by PixelCrypt Vault
  - RS analysis estimates 1% hidden data. Up to 15% is normal
```

| Part | Meaning |
|---|---|
| `Risk` | The level and score. The score is the most serious single finding |
| Lines with `!` | Suspicious findings |
| Lines with `-` | Small oddities and other information |
| `Not checked` | A test that couldn't run on this picture, and why |

| Level | Score | Meaning |
|---|---|---|
| HIGH | 70-100 | Something that normal pictures don't contain |
| MEDIUM | 40-69 | Worth looking at. It may have a harmless cause |
| LOW | 1-39 | A small oddity, such as padding or a second photo added by a phone |
| NONE FOUND | 0 | Nothing found by the tests that ran. "Not checked" lines name the ones that didn't |

### What the samples show

| Picture | Result | Why |
|---|---|---|
| `clean.jpg`, `clean.png` | NONE FOUND | Nothing is hidden |
| `message-in-pixels.png` | HIGH, 95 | A readable message in the lowest pixel bits |
| `pixelcrypt-vault` (`.png`, `.jpg`, `.bmp`, `.gif`) | HIGH, 100 | A password store made by PixelCrypt Vault |
| `stego-password-vault.bmp` | HIGH, 90 | Scrambled text made by Stego Password Vault |
| `zip-behind-picture.jpg` | HIGH, 90 | A ZIP archive after the end of the picture |
| `scattered-bits.png` | MEDIUM, 60 | About 26% of the lowest bits look like hidden data |
| `new-vault.png` | NONE FOUND | It does hold a vault, made by Phantixel itself. This shows that "none found" is not proof |

## 4. Cleaning

```powershell
.\phantixel samples\pixelcrypt-vault.png --clean
```

```text
samples\pixelcrypt-vault.png
  Risk before: HIGH (100 out of 100)
  - Left out: 77 bytes after the end of the picture
  - The lowest bit of every colour was cleared
  Risk after: NONE FOUND
  Saved as samples\pixelcrypt-vault-clean.png
```

- **One picture:** the copy is saved next to it, as `photo-clean.png`.
- **A folder:** the copies go to a new folder with the same subfolders, such as `Pictures-clean`. Files that aren't pictures are not copied.
- **Nothing is ever overwritten.** If a name is taken, the copy gets a number.
- **Comments and camera information are removed too,** including where a photo was taken. Only the way up of a photo is kept, along with the timing of an animated GIF.

If a picture is damaged, or of a kind that can't be fully rebuilt, no copy is saved and Phantixel says why.

A clean copy isn't quite the original. See [Limits](RESULTS.md#limits) for what can change.

## 5. Password vault

> **Before you rely on it**
>
> - **If you forget the master password, the passwords are gone.** There is no way around it.
> - **Keep a second copy of the vault picture.** Editing, resizing, converting or cleaning the picture destroys the vault. So does sending it through an app that makes pictures smaller, such as WhatsApp.
> - **No outside expert has checked it.** It uses well-known encryption, but for important accounts an established password manager such as KeePass or Bitwarden is the safer choice.

### Try the sample vault

```powershell
.\phantixel --vault samples\new-vault.png
```

The master password is `violet tractor sunrise 71`. It holds two invented entries.

Nothing appears on the screen while you type a password. That is on purpose.

### Make your own

```powershell
.\phantixel --new-vault photo.jpg
```

1. Choose a PNG, JPG or BMP. A photo works best. Drawings and screenshots get a warning, because changes are easier to spot in flat colour.
2. Type a master password of at least 15 characters, twice. Four or five random words are strong and easy to remember.
3. Phantixel saves `photo-vault.jpg` with an empty vault in it. The original picture isn't changed.

Then the menu opens:

```text
The vault is empty
  1  List them
  2  Show one
  3  Add one
  4  Remove one
  5  Change the master password
  6  Close
Choose 1 to 6:
```

- **Adding (3):** leave the password empty to get a strong one of 20 characters.
- **Showing (2):** press Enter afterwards to clear the screen.
- **Saving** happens by itself after every change. The new picture is opened again as a test before it replaces the old one.

### How many passwords fit

| Picture | Room for about |
|---|---|
| PNG or BMP, 120 x 90 | 4 passwords |
| PNG or BMP, 640 x 480 | 190 passwords |
| JPG, 640 x 480 | 4 passwords, in one test photo |
| JPG, 1920 x 1080 | 30 passwords, in one test photo |

If a picture is too small, Phantixel says roughly how much larger it needs to be.

## 6. Using it in scripts

| Exit code | When scanning | With `--clean` |
|---|---|---|
| 0 | Nothing suspicious was found | Every picture was cleaned |
| 1 | Something with MEDIUM or HIGH risk was found | Not used |
| 2 | A picture or folder could not be opened | A picture could not be cleaned |

If a scan finds something suspicious and also fails on a file, the exit code is 1.

```powershell
.\phantixel C:\Users\me\Downloads
if ($LASTEXITCODE -eq 1) { Write-Host "Check the pictures listed above" }
```

## 7. Messages and what to do

| Message | What it means |
|---|---|
| `there is no such file or folder` | Check the path. Put it in quotes if it has spaces |
| `Phantixel only works with PNG, JPG, BMP and GIF pictures` | WebP, HEIC, TIFF and other kinds aren't checked |
| `it is named like a picture but isn't one` | The file's contents don't match its name. Be careful with it |
| `the image data is damaged or incomplete` | The picture can't be rebuilt, so no clean copy was saved |
| `it is larger than 200 MB` | Phantixel doesn't read files that large |
| `this picture is too small` | Choose a larger picture for the vault |
| `That doesn't open anything` | The master password is wrong, or the picture holds no vault. Nobody can tell which |
| `the password is right, but the vault is damaged` | The picture was changed after it was saved. Use your second copy |
