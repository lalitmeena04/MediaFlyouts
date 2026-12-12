# Firefox add-on source

This package builds the Firefox add-on in `browser-extension/`.

## Requirements

- Windows 10 or Windows 11.
- Windows PowerShell 5.1, included with Windows.
- .NET Framework 4.7.2 or later, included with supported Windows versions.
- No Node.js, npm, or third-party packages are required.

The icon generator uses the .NET `System.Drawing` and `System.IO.Compression`
libraries available to Windows PowerShell.

## Build

1. Extract the source archive.
2. Open Windows PowerShell in the extracted folder.
3. Run:

   ```powershell
   powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build.ps1
   ```

4. Find the add-on ZIP under `dist\MediaFlyouts-Firefox-1.2.0.zip`.

The build script runs `tools\generate_icon.ps1` using the included master
artwork at `packaging\assets\MediaFlyouts.png`. It then puts the Firefox
manifest, the three JavaScript files, and the 48 px and 96 px icons into the
ZIP. The manifest is named `manifest.json` inside the ZIP.

The JavaScript and manifest are included as authored. They are not
transpiled, concatenated, minified, or otherwise processed. Only the PNG icon
assets are generated from the included artwork. The script checks the archive
file list and the Firefox manifest version after building.
