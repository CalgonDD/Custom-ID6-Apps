"""Generate minimal TextDBFile zips for every app (MBoost, MShift, MHDLive, MCodes, MStrobe, MTemps, MLaunch).

These apps use inline text="..." attributes in their XML, so no text IDs are
ever actually looked up from these files - the content doesn't matter. What
matters is that a TextDBFile parameter and a validly-structured zip exist at
all, matching the shape every other known-working RHMI plugin (e.g. NbtAad)
provides, instead of omitting the parameter entirely.
"""
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

ROOT = Path(__file__).resolve().parents[1] / "plugin"

# locale => display name, matching the set NbtAad's own text db ships.
LOCALES = {
    "en-US": "English (US)",
    "en-UK": "English (UK)",
    "de": "Deutsch",
    "es-ES": "Espanol (ES)",
    "es-US": "Espanol (US)",
    "fr-FR": "Francais (FR)",
    "fr-CA": "Francais (CA)",
    "it": "Italiano",
    "pt": "Portugues",
    "ru": "Russkiy",
}


def build(name):
    with ZipFile(ROOT / f"{name}_ALL_Texts.zip", "w", ZIP_DEFLATED) as archive:
        for locale, display in LOCALES.items():
            archive.writestr(ZipInfo(f"{locale}.txt"), f"100000={display}\n", ZIP_DEFLATED)


if __name__ == "__main__":
    for app in ("MBoost", "MShift", "MHDLive", "MCodes", "MStrobe", "MTemps", "MLaunch"):
        build(app)
