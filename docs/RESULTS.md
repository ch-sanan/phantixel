# Results and limits

[Back to the main page](../README.md)

- [Measured results](#measured-results)
- [Limits](#limits)

## Measured results

**Normal pictures.** 13,436 pictures from Windows and installed programs: 0 HIGH and 25 MEDIUM. Of those 25:

- 17 really do contain the end of an older, larger picture they were saved over
- 1 is a text file named `.jpg`
- 7 are false alarms from RS analysis

These pictures were also used to set the limits, so a fairer test is a separate set of 279 that were not. There, 4 were false alarms (1.4%), and one of those was rated HIGH.

**Pictures with hidden data.**

| What was hidden | Rated MEDIUM or HIGH |
|---|---|
| ZIP, program, script, text, Base64 or encrypted data added to the end | 336 of 336 |
| Files made by PixelCrypt Vault, all four types | 135 of 135 |
| Stego Password Vault text in photos: 6 / 9 / 12 / 20 or more characters | 18% / 95% / 98% / 100% |
| The same in the 279 mixed pictures: 12 / 20 / 50 characters | 80% / 87% / 90% |
| Readable message in the lowest bits*: 14 / 20 / 30 characters | 85% / 94% / over 99% |
| Random data scattered over 10% / 15% / 20% / 30% of the lowest bits* | 4% / 19% / 91% / 100% |
| Random data filling the first 2% / 5% / 10% of the picture* | 51% / 77% / 94% |

\* Measured on the 279 pictures that were not used to set the limits.

**Cleaning.**

| Test | Result |
|---|---|
| Different normal pictures cleaned, then compared with the originals using another program (Pillow) | 7,083 of 7,083 were cleaned |
| Largest change of a visible colour in PNG, BMP and GIF | 1 out of 255 |
| JPG quality compared with the original (PSNR, where 40 dB or more is hard to see) | typically 43 dB, lowest 27 dB |
| File size compared with the original | typically 1-12% smaller, at most 2.4 times as large |
| Pictures that PixelCrypt Vault and Stego Password Vault could still read their passwords from | 300 of 300 before, 0 of 300 after |
| Pairs of PNG, BMP and GIF files that show the same picture but hide different data | 200 of 200 pairs gave identical copies |
| JPGs with data in 11 places around the picture | gone in 330 of 330 |
| Bits hidden inside the compressed JPG image, the way Jsteg, F5 and Steghide do it | 50% come back right, the same as guessing |

The last test copied how those tools work. The tools themselves were not used.

**Vault.**

| Test | Result |
|---|---|
| Encryption compared with published answers, OpenSSL and a separate AES-GCM | 302 of 302 the same |
| Each hidden bit changed on its own, in a PNG, a JPG and a BMP | 7,776 of 7,776 changes noticed |
| Wrong passwords that differ slightly from the right one | 0 of 20,000 opened anything |
| Vaults of 10 passwords in normal pictures | 720 of 720 opened again, also after 20 more saves. Another 384 pictures were too small, and 19 were GIFs or see-through |
| Largest colour change in a PNG or BMP | 1 out of 255 after one save, 2 after many |
| JPG quality compared with the original (PSNR) | 45 dB or more |
| Those pictures rated MEDIUM or HIGH by this scanner: before / with 10 passwords / the same after 20 more saves / with a full vault | 2 / 3 / 3 / 5 |
| Vaults left after cleaning the picture | 0 of 720 |
| Damaged vault pictures | about 42,000 tried without a crash, a hang or a wrong password shown |

A separate program, written only from the description in `vault.h`, could open the vaults as well.

**Damaged files.** About 258,000 randomly damaged files were scanned and cleaned with memory checks on, without a crash or a hang.

## Limits

- **"None found" is not proof.** Small amounts of scattered, encrypted data can't be told apart from normal noise. This program's own vault is an example: the scanner almost never notices it.
- **Cleaning works on the lowest bit.** Data hidden in the second-lowest bit or higher can survive in a PNG or BMP. So can marks that are built to survive editing, such as watermarks, and anything you can see in the picture itself.
- **A clean copy is not quite the original.** It loses its print size, 16-bit colour becomes 8-bit, animated PNGs keep only their first picture, and colours may shift slightly if the picture used an unusual colour profile. Heavily compressed JPGs get a little noisier.
- **Not cleaned:** compressed (RLE) BMPs, and rare JPGs with arithmetic coding, lossless compression or 12-bit colour.
- **The vault can't protect a computer that is already infected.** A program that records typing or reads memory gets the passwords while the vault is open.
- **The original picture gives the vault away.** Comparing it with the vault picture shows that something is hidden, though not what. The same goes for older versions of the vault picture, such as those that OneDrive keeps. Those also still open with the master password they had then.
- **Hiding works best in photos.** Drawings and screenshots get a warning, because changes are easier to spot in flat colour. The hiding was only tested with this scanner, not with other detection tools.
- **The vault needs Windows and a large enough picture.** A PNG or BMP of 120 x 90 pixels holds about 4 passwords, and one of 640 x 480 about 190. JPGs hold far fewer: about 4 at 640 x 480 and 30 at 1920 x 1080 in one test photo. Small or heavily compressed ones have no room. GIFs are not supported, because with at most 256 colours the changes would show.
- **PBKDF2 is not the strongest choice.** Argon2id slows down graphics cards much more, but Windows doesn't have it built in.
- **RS analysis is a clue, not proof.** Drawings and smooth skies can fool it. One normal photo scored 44%.
- **JPG:** the scanner doesn't check for data hidden inside the compressed image itself, as Steghide does. It checks everything around it. The cleaner handles both.
- **GIF, and PNG with a colour list or 16-bit colour:** the structure is checked but the pixels are not.
- **WebP, HEIC and TIFF** are counted but not checked.
- **Real phone photos have not been tried.** Extra pictures, motion videos and Samsung data were tested with files built to match those formats. Other phone brands may add data that Phantixel reports as unknown or scrambled.
- **Linux:** the code has a Linux version of its file handling. It compiles, but it has not been run on Linux.
- **Large folders:** Windows checks each file as it opens, so folders with many non-picture files go at roughly 400 files per second. Files over 200 MB and paths over 260 characters are reported but not scanned.

