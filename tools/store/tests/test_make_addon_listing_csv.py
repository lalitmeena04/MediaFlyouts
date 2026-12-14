import csv
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


STORE_DIR = Path(__file__).resolve().parent.parent


class MakeAddonListingCsvTest(unittest.TestCase):
    def test_import_uses_addon_folder_as_asset_root(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            scripts = root / "scripts"
            scripts.mkdir()
            script = scripts / "make_addon_listing_csv.py"
            shutil.copy2(STORE_DIR / "scripts" / script.name, script)
            folder = root / "import" / "addon-import"
            folder.mkdir(parents=True)
            (folder / "pro-icon.png").write_bytes(b"icon")
            export = root / "export.csv"
            with export.open("w", encoding="utf-8-sig", newline="") as file:
                writer = csv.writer(file)
                writer.writerow(["Field", "ID", "Type (Type)", "default"])
                writer.writerow(["Title", "1", "Text", ""])
                writer.writerow(["Description", "2", "Text", ""])
                writer.writerow(["StoreLogo300x300", "3", "Image", ""])
            subprocess.run([sys.executable, str(script), "pro", str(export)], check=True, capture_output=True)
            with (folder / "pro-listing-import.csv").open(encoding="utf-8-sig", newline="") as file:
                rows = {row["Field"]: row for row in csv.DictReader(file)}
            self.assertEqual(rows["StoreLogo300x300"]["en-us"], "addon-import/pro-icon.png")
            self.assertEqual(rows["Title"]["en-us"], "MediaFlyouts Pro")


if __name__ == "__main__":
    unittest.main()
