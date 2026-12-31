import tempfile
import unittest
from pathlib import Path
from zipfile import ZipFile

from build_macos import extract_payload_archive


class MacOSPayloadArchiveTest(unittest.TestCase):
    def test_extracts_new_apps_and_mhdlive_v2_payload(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            archive = root / "payload.zip"
            destination = root / "extracted"
            entries = {
                "payload/MHybrid/MHybrid.manifest": "MHybrid",
                "payload/SaveDiag/SaveDiag.manifest": "SaveDiag",
                "payload/MDrive/MDrive.manifest": "MDrive",
                "payload/MxDrive/MxDrive.manifest": "MxDrive",
                "payload/MDPF/MDPF.manifest": "MDPF",
                "payload/MTyres/MTyres.manifest": "MTyres",
                "payload/mhdlive-v2/MHDLive.xml": "MHDLive V2",
                "payload/unknown/ignored": "ignored",
            }
            with ZipFile(archive, "w") as payload:
                for name, content in entries.items():
                    payload.writestr(name, content)

            extract_payload_archive(archive, destination)

            for name, content in entries.items():
                path = destination / Path(*Path(name).parts[1:])
                if name.startswith("payload/unknown/"):
                    self.assertFalse(path.exists())
                else:
                    self.assertEqual(path.read_text(), content)


if __name__ == "__main__":
    unittest.main()
