import csv
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


LANGS = ["en-us", "ar", "zh-hans", "fr-fr", "de-de", "hi", "id", "ja", "ko", "pt-br", "es-es"]
STORE_DIR = Path(__file__).parent


class MakeListingCsvTest(unittest.TestCase):
    def setUp(self):
        self.temp_dir = tempfile.TemporaryDirectory()
        self.root = Path(self.temp_dir.name)
        shutil.copy2(STORE_DIR / "make_listing_csv.py", self.root / "make_listing_csv.py")
        (self.root / "showcase").mkdir()
        shutil.copy2(STORE_DIR / "showcase" / "captions.json", self.root / "showcase" / "captions.json")
        screenshot = self.root / "screenshots" / "showcase" / "en" / "01-overview.png"
        screenshot.parent.mkdir(parents=True)
        screenshot.write_bytes(b"test image")
        (self.root / "screenshots" / "dashboard-en.png").write_bytes(b"old dashboard")

        self.export = self.root / "export.csv"
        header = ["Field", "ID", "Type (Type)", "default"] + LANGS
        rows = [
            ["ReleaseNotes", "1", "Text", ""] + [f"old {lang}" for lang in LANGS],
            ["DesktopScreenshot1", "2", "Image", ""] + [""] + ["https://example.test/old.png"] * (len(LANGS) - 1),
            ["DesktopScreenshot9", "3", "Image", ""] + ["https://example.test/dashboard.png"] * len(LANGS),
            ["DesktopScreenshot10", "4", "Image", ""] + ["https://example.test/old.png"] * len(LANGS),
        ]
        with self.export.open("w", encoding="utf-8-sig", newline="") as file:
            writer = csv.writer(file, lineterminator="\r\n")
            writer.writerow(header)
            writer.writerows(rows)

    def tearDown(self):
        self.temp_dir.cleanup()

    def run_generator(self, *args):
        return subprocess.run(
            [sys.executable, str(self.root / "make_listing_csv.py"), str(self.export), *args],
            check=True,
            capture_output=True,
            text=True,
        )

    def test_language_option_writes_a_single_localized_package(self):
        self.run_generator("--language", "en-us")

        package = self.root / "import" / "en-us"
        self.assertEqual(
            {path.name for path in package.iterdir()},
            {"listing-import.csv", "showcase-en-01-overview.png"},
        )
        with (package / "listing-import.csv").open(encoding="utf-8-sig", newline="") as file:
            rows = {row["Field"]: row for row in csv.DictReader(file)}

        self.assertIn("One media flyout.", rows["ReleaseNotes"]["en-us"])
        self.assertIn("نافذة وسائط واحدة.", rows["ReleaseNotes"]["ar"])
        self.assertEqual(rows["DesktopScreenshot1"]["en-us"], "en-us/showcase-en-01-overview.png")
        self.assertTrue(all(not rows["DesktopScreenshot1"][lang] for lang in LANGS if lang != "en-us"))
        self.assertTrue(all(not rows["DesktopScreenshot9"][lang] for lang in LANGS))
        self.assertFalse(any("dashboard" in path.name for path in package.iterdir()))
        self.assertEqual(rows["DesktopScreenshot10"]["en-us"], "https://example.test/old.png")
        self.assertTrue(all(not rows["DesktopScreenshot10"][lang] for lang in LANGS if lang != "en-us"))

    def test_default_writes_one_folder_per_language(self):
        self.run_generator()

        output = self.root / "import"
        self.assertEqual({path.name for path in output.iterdir()}, set(LANGS))
        for lang in LANGS:
            self.assertTrue((output / lang / "listing-import.csv").is_file())
            with (output / lang / "listing-import.csv").open(encoding="utf-8-sig", newline="") as file:
                rows = {row["Field"]: row for row in csv.DictReader(file)}
            self.assertTrue(all(not rows["DesktopScreenshot9"][code] for code in LANGS))


if __name__ == "__main__":
    unittest.main()
