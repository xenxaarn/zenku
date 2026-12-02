# Fluent icon theme

The compositor's app and menu icons in `assets/icons/` were rasterized from
the **Fluent icon theme** by vinceliuice:

    https://github.com/vinceliuice/Fluent-icon-theme

The following scalable app icons were used, rendered to 24x24 PNG32 with
ImageMagick:

| Zenku icon      | Source icon              |
|-----------------|--------------------------|
| `terminal.png`  | `terminal.svg`           |
| `files.png`     | `file-manager.svg`       |
| `edit.png`      | `text-editor.svg`        |
| `calc.png`      | `calc.svg`               |
| `settings.png`  | `preferences-system.svg` |
| `about.png`     | `help-browser.svg`       |
| `menu.png`      | `view-app-grid.svg`      |

`scripts/mkicons.py` packs the PNGs into the guest's `ZICO` icon format at
build time.

## License

The Fluent icon theme is licensed under the **GNU General Public License,
version 3**. A copy of that license is in `COPYING` in this directory. The
rasterized icons in `assets/icons/` remain under the GPLv3; the rest of Zenku
is MIT.
