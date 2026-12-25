# How it works

[Back to the main page](../README.md)

1. [Where data can hide in a picture](#1-where-data-can-hide-in-a-picture)
2. [The lowest bit](#2-the-lowest-bit)
3. [Scanning](#3-scanning)
4. [Cleaning](#4-cleaning)
5. [The password vault](#5-the-password-vault)
6. [The code](#6-the-code)

## 1. Where data can hide in a picture

```mermaid
flowchart TB
    subgraph F["A picture file"]
        direction TB
        H["Header<br/>type, width, height"] --> I["Information sections<br/>comments, camera data"]
        I --> D["Image data<br/>the pixels"]
        D --> E["End marker"]
        E --> X["Extra bytes<br/>picture viewers ignore these"]
    end
    I -.- A1["Hidden in comments or<br/>unknown sections"]
    D -.- A2["Hidden in the lowest bits<br/>of the colours"]
    X -.- A3["Whole files added<br/>to the end"]
```

A picture viewer stops at the end marker and ignores what it doesn't need. So a file can hold a lot more than a picture and still open normally.

## 2. The lowest bit

Each colour of a pixel is a number from 0 to 255, stored in 8 bits. Changing the lowest bit changes the colour by only 1, which nobody can see. Many tools hide one bit of data there.

```mermaid
flowchart LR
    A["Original colour<br/>200 = 1100100<b>0</b>"] -->|"hide a 1"| B["New colour<br/>201 = 1100100<b>1</b>"]
    B --> C["Looks the same"]
```

A picture of 400 x 300 pixels has 360,000 colour values, enough for 45,000 hidden characters.

## 3. Scanning

```mermaid
flowchart TB
    P["File"] --> K{"What do its first<br/>bytes say it is?"}
    K -->|"PNG, JPG, BMP or GIF"| S["1. File structure<br/>find bytes that don't belong"]
    K -->|"something else, but<br/>named like a picture"| W["Report what<br/>it really holds"]
    S --> ID["Work out what those bytes are:<br/>ZIP, program, script, text, encrypted"]
    ID --> G{"Can the pixels<br/>be tested?"}
    G -->|"no: JPG, GIF and<br/>some PNGs"| N["Add a 'Not checked' line"]
    G -->|yes| M["2. Messages in the lowest bits<br/>up to 28 reading orders"]
    M --> R["3. RS analysis<br/>how much looks changed?"]
    N --> Z["Score = most serious finding"]
    R --> Z
    W --> Z
```

1. **File structure.** Every picture type has a fixed layout. Phantixel walks through it and reports bytes that don't belong: after the end marker, between sections, behind the last pixel, or in comments and information blocks. It then works out what those bytes are.
2. **Messages in the lowest pixel bits.** Phantixel reads those bits in up to 28 orders and looks for text or known file types. It also recognises text scrambled with XOR, without needing the key, because XOR-ing ordinary text with an ordinary key leaves the top bit of every character at 0.
3. **RS analysis.** Encrypted data looks random, so there is no text to find. RS analysis (Fridrich, Goljan and Du, 2001) estimates how much of the picture was changed, by comparing how two kinds of tiny change affect its smoothness.

The score is the most serious single finding. Adding findings up would make a few harmless oddities look like an attack.

## 4. Cleaning

Phantixel doesn't try to cut the bad parts out. It reads the picture and writes a completely new file from it, so anything that isn't needed to show the picture stays behind, even if Phantixel has no idea what it is. Security companies call this content disarm and reconstruction.

```mermaid
flowchart TB
    O["Original<br/>never changed"] --> P["Read only<br/>the picture"]
    P --> B["Clear the<br/>lowest bits"]
    B --> N["Write a<br/>new file"]
    N --> S{"Scan it:<br/>anything found?"}
    S -->|no| Y["Save the copy"]
    S -->|yes| X["Don't save it,<br/>and say why"]
```

1. **Everything around the picture is dropped:** extra data, comments, camera information (including where a photo was taken), thumbnails and colour profiles. Only the way up of a photo is kept, along with the timing of an animated GIF.
2. **The lowest bits are cleared.** In PNG, BMP and GIF, the lowest bit of each colour becomes a copy of the highest one, so it no longer says anything new. A colour changes by 1 out of 255 at most. Lists of colours are also sorted, because their order can hide data. In a JPG, the lowest bits of the compressed numbers are replaced by random ones.
3. **The copy is scanned.** If anything is found, it is not saved.

## 5. The password vault

```mermaid
flowchart TB
    MP["Master password"] --> KDF["PBKDF2 with SHA-256<br/>1,000,000 rounds"]
    SALT["Random salt<br/>16 bytes"] --> KDF
    KDF --> MK["Main key"]
    MK --> K1["Key for the places"]
    MK --> K2["Key for the contents<br/>new for every save"]
    PW["Your passwords"] --> AES["AES-256-GCM"]
    K2 --> AES
    AES --> ENC["Encrypted data<br/>looks like random bits"]
    K1 --> HIDE["Scatter the bits<br/>over the picture"]
    ENC --> HIDE
    PIC["Your picture"] --> HIDE
    SALT --> HIDE
    HIDE --> OUT["Vault picture"]
```

1. **The master password becomes a key.** PBKDF2 with SHA-256 repeats its work 1,000,000 times, so every guess takes an attacker time. [OWASP](https://cheatsheetseries.owasp.org/cheatsheets/Password_Storage_Cheat_Sheet.html) asks for at least 600,000. A random salt makes sure that equal passwords give different keys. Master passwords need at least 15 characters, which is what [NIST](https://pages.nist.gov/800-63-4/sp800-63b/authenticators) requires when a password is the only protection.
2. **The passwords are encrypted** with AES-256-GCM. It also notices if even one bit was changed. The encryption is the one built into Windows, not home-made.
3. **The result is hidden in the lowest bits,** at places that depend on the key and are spread over the whole picture. A PNG or BMP uses the colours of the pixels. A JPG uses the numbers of its compressed image, so it stays a JPG. At most 1 place in 10 is used. Only the salt is at places that anyone can work out, but it looks like noise and is no secret.

There is no marker to search for. Without the password, nobody can tell a wrong password from a picture that holds no vault. The encryption is what protects the passwords, though. The hiding only avoids attention.

Every change is saved at once, encrypted with a new key. The new picture is opened again as a test before it replaces the old one. A vault stays in the same places until you change the master password, so saving it often leaves no more traces than saving it once.

### Opening a vault

```mermaid
sequenceDiagram
    participant U as You
    participant P as Phantixel
    participant V as Vault picture
    U->>P: Master password
    P->>V: Read the salt
    P->>P: Work out the keys (slow on purpose)
    P->>V: Collect the bits from the secret places
    alt The seal is correct
        P->>U: Show the menu
    else The seal is wrong
        P->>U: Wrong password, or no vault here
    end
```

### Compared with the earlier projects

| | Older vaults | This vault |
|---|---|---|
| Encryption | XOR with the password | AES-256-GCM |
| Master passwords that one processor core can try per second | about 190 million (PixelCrypt Vault) | about 2 |
| Changes to the picture | often not noticed | every changed bit of the vault is noticed |
| Where the data is | behind a marker, or from the first pixel on | at places that depend on the password |
| Passwords that contain the `\|` sign or a letter of the key | cut short | work |

## 6. The code

```mermaid
flowchart TB
    MAIN["main.cpp<br/>command line and output"] --> SC["scanner.h<br/>scan or clean one file"]
    MAIN --> VM["vault_menu.h<br/>questions and answers"]
    VM --> V["vault.h<br/>encrypt and hide"]
    VM --> SC
    V --> CR["crypto.h<br/>Windows encryption"]
    V --> CO["cover.h<br/>places that hold a bit"]
    SC --> FO["formats.h<br/>list of picture types"]
    FO --> PNG["png.h"]
    FO --> JPG["jpg.h"]
    FO --> BMP["bmp.h"]
    FO --> GIF["gif.h"]
    PNG --> IF["image_format.h<br/>the class they all follow"]
    JPG --> IF
    BMP --> IF
    GIF --> IF
```

| File | What it does |
|---|---|
| `main.cpp` | Reads the command line and prints the results |
| `scanner.h` | Runs every check on one file, or makes its clean copy |
| `image_format.h` | `ImageFormat`, the class that every picture type follows |
| `png.h`, `bmp.h`, `gif.h`, `jpg.h` | One class each: checks the file, reads the picture and rebuilds it |
| `formats.h` | The list of picture types |
| `identify.h` | Works out what a block of unexpected bytes is |
| `lowbits.h` | Message search and RS analysis |
| `cleaning.h` | The cleaning steps that the picture types share |
| `vault_menu.h` | The questions and answers for using a vault |
| `vault.h` | Encrypts the passwords and hides them in a picture |
| `cover.h` | A picture seen as places that can hold a bit |
| `crypto.h` | Uses the encryption built into Windows |
| `jpeg.h` | Takes a JPG apart and writes it again |
| `inflate.h`, `deflate.h` | Unpack and pack PNG image data (unpacking method from Mark Adler's "puff") |
| `lzw.h` | Unpacks and packs GIF image data |
| `huffman.h` | Short codes for common values, used by PNG and JPG |
| `report.h` | Findings, score and risk level |
| `files.h` | Opens and saves files and reads typing, on Windows and Linux |
| `bytes.h` | Safe reading of numbers and text from raw bytes |
| `tests.cpp` | 112 automatic checks |

To support another picture type, write a class that follows `ImageFormat` and add it to `allFormats()`. The scanner doesn't need to change.
