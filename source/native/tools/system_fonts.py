"""Arial from the computer's own fonts folder (Arial is not shipped with this project).

`FONTS / "arialbd.ttf"` gives the installed file: C:/Windows/Fonts on Windows, or the macOS name under
/System/Library/Fonts/Supplemental (or /Library/Fonts) on a Mac."""
from pathlib import Path

WINDOWS = Path("C:/Windows/Fonts")
MAC_FOLDERS = (Path("/System/Library/Fonts/Supplemental"), Path("/Library/Fonts"))
MAC_NAMES = {"arial.ttf": "Arial.ttf", "arialbd.ttf": "Arial Bold.ttf", "ARIALNB.TTF": "Arial Narrow Bold.ttf"}


class _SystemFonts:
    def __truediv__(self, name):
        for path in [WINDOWS / name] + [folder / MAC_NAMES.get(name, name) for folder in MAC_FOLDERS]:
            if path.is_file():
                return path
        raise FileNotFoundError(f"{name}: Arial is not installed on this computer (looked in {WINDOWS} and "
                                f"{', '.join(str(f) for f in MAC_FOLDERS)})")


FONTS = _SystemFonts()
