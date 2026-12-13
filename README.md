# Xenosaga Episode I — Albedo Visual Restoration v0.5.0

**No game assets or game images are provided.** This download includes no screenshots, disc images, cutscenes, audio, models, textures or prebuilt mod. The builder uses your own US and Japanese copies of Xenosaga Episode I. Your game data stays on your PC.

I made this for anyone who wants to see the original Japanese version of Albedo’s scenes while keeping the English voices and subtitles.

## What changed since v0.4.0

- **Subtitles without the dark band.** The builder now reconstructs the picture behind the Japanese lettering and adds the English lines with a thin outline. You can see more of the scene while characters are talking. Small artifacts may still show up around the lettering.
- **Two longer shots.** I restored another 114 frames (about 3.8 seconds) where v0.4.0 cut back to the US footage in the middle of a shot.
- **More precise sound edits.** I reworked the impact under Albedo’s laughter and shortened the edits around the clicks. This leaves more of the original English mix untouched. The effects are optional.

**Already using v0.4.0?** Download the new builder and rebuild the mod from your two game copies. Close the game, move the old `.zpk` out of `mods/x1` and put the new one in its place. Updating the builder alone won’t change your installed mod.

## What it restores

- Seven Japanese files for Albedo’s character models, skeletons and textures.
- About two minutes of selected Japanese footage in the Song of Nephilim sequence, including the knife shots, original camera angles and MOMO’s reactions.
- An optional sound edit that recreates a brief impact under Albedo’s laughter and restores a few clicks from the Japanese mix. The impact is an approximation.

This is a **partial restoration**. Other movies and the later mind-reading shots keep their US presentation.

## What you need

- Windows 64-bit and [Project Zohar](https://github.com/OpokXeno/project-zohar/releases). I tested this with version 0.1.3 and the Field Minimap mod.
- Your **US copy** (SLUS-20469) and the **original Japanese release** (SLPS-29002). For each one, use your own ISO or converted `main.zpk`. Other editions may fail verification.
- A few GB of working space, plus about 10 GB for each ISO you need to convert.

## Build and install

1. Download [Episode-I-Builder.exe](https://github.com/CursedTolonos/project-zohar/releases/download/episode-i-restoration-v0.5.0/Episode-I-Builder.exe) and open it. The standalone app includes Python.
2. Select the Project Zohar folder containing `zconv.exe` and `zmod.exe`.
3. Select your US game file and your Japanese game file. If the builder found your installed US pack, check the path.
4. Choose a new output file, such as `episode1-restoration.zpk`. Leave **Include experimental sound effects** checked to try the sound edit. Clear it to keep the original US audio unchanged.
5. Click **Build mod**. Once verification finishes, click **Open output folder**.
6. Copy the generated `.zpk` into your Project Zohar user folder under `mods/x1`. Enable **Episode I - Albedo Visual Restoration** in the mod list and start the US game. Keep only one version active.

Disable the mod to go back to the original presentation. If you rebuild, move the previous output first or choose a new filename.

Please share the builder link and keep the generated mod private. If something looks off, let me know which scene you were in, your Project Zohar version and whether you enabled the sound edit. Please leave game files out of bug reports.

**Windows executable SHA-256**  
`cd5d0e7f5e3dc1485e0c2d4c20dd75b0102d5fe5202de45fd5ab4737b6243019`

## Optional source build

On Windows with Python 3.14 installed, extract the source archive and run `Build.cmd` for the command-line version. It installs the pinned NumPy, OpenCV and PyAV packages in a local virtual environment.

To build the standalone GUI yourself, run these commands from the extracted folder in PowerShell.

```powershell
py -3.14 -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements.txt pyinstaller==6.22.3
.\.venv\Scripts\python.exe -m PyInstaller --clean Episode-I-Builder.spec
```

The executable is written to `dist`. The builder verifies the eight required files in each game copy against SHA-256 checksums, checks the movie frame count and audio, then runs `zmod check` before saving your mod.


