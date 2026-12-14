import csv
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


LANGS = ["en-us", "ar", "zh-hans", "fr-fr", "de-de", "hi", "id", "ja", "ko", "pt-br", "es-es"]
STORE_DIR = Path(__file__).resolve().parent.parent


class MakeListingCsvTest(unittest.TestCase):
    def setUp(self):
        self.temp_dir = tempfile.TemporaryDirectory()
        self.root = Path(self.temp_dir.name)
        (self.root / "scripts").mkdir()
        shutil.copy2(STORE_DIR / "scripts" / "make_listing_csv.py", self.root / "scripts" / "make_listing_csv.py")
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
            [sys.executable, str(self.root / "scripts" / "make_listing_csv.py"), str(self.export), *args],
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

        self.assertIn("Discord", rows["ReleaseNotes"]["en-us"])
        self.assertIn("Discord", rows["ReleaseNotes"]["ar"])
        self.assertNotEqual(rows["ReleaseNotes"]["ar"], rows["ReleaseNotes"]["en-us"])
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

    def test_single_language_trailer_omits_other_language_columns(self):
        trailers = self.root / "import" / "trailers"
        trailers.mkdir(parents=True)
        for suffix in (".mp4", ".png"):
            (trailers / f"flow-en-us{suffix}").write_bytes(b"trailer")
        with self.export.open("a", encoding="utf-8", newline="") as file:
            writer = csv.writer(file)
            for i, field in enumerate(("Trailer1", "TrailerThumbnail1", "TrailerTitle1", "Trailer2")):
                writer.writerow([field, str(i + 30), "Text" if field == "TrailerTitle1" else "Image", ""]
                                + ["https://example.test/keep"] * len(LANGS))
        self.run_generator("--language", "en-us", "--include-trailer")
        folder = self.root / "import" / "en-us"
        with (folder / "listing-import.csv").open(encoding="utf-8-sig", newline="") as file:
            rows = {r["Field"]: r for r in csv.DictReader(file)}
        self.assertEqual(rows["Trailer1"]["en-us"], "en-us/flow-en-us.mp4")
        self.assertEqual(rows["TrailerThumbnail1"]["en-us"], "en-us/flow-en-us.png")
        self.assertEqual(rows["TrailerTitle1"]["en-us"], "MediaFlyouts — Stay in the flow")
        self.assertEqual(rows["Trailer2"]["en-us"], "https://example.test/keep")
        self.assertTrue(all(lang not in rows["Trailer1"] for lang in LANGS[1:]))
        self.assertEqual((folder / "flow-en-us.mp4").read_bytes(), b"trailer")
        self.assertEqual((folder / "flow-en-us.png").read_bytes(), b"trailer")
        with self.assertRaises(subprocess.CalledProcessError) as error:
            self.run_generator("--language", "en-us", "--include-trailer", "--screenshots-only")
        self.assertIn("cannot be combined", error.exception.stderr)
        (trailers / "flow-en-us.png").unlink()
        with self.assertRaises(subprocess.CalledProcessError) as error:
            self.run_generator("--language", "en-us", "--include-trailer")
        self.assertIn("missing trailer asset", error.exception.stderr)

    def test_single_language_trailer_rejects_local_paths_in_export(self):
        with self.export.open("a", encoding="utf-8", newline="") as file:
            writer = csv.writer(file)
            for i, field in enumerate(("Trailer1", "TrailerThumbnail1", "TrailerTitle1")):
                writer.writerow([field, str(i + 30), "Text" if field == "TrailerTitle1" else "Image", ""]
                                + [""] * len(LANGS))
            writer.writerow(["Trailer2", "40", "Image", "", "en-us/other.mp4"] + [""] * (len(LANGS) - 1))
        with self.assertRaises(subprocess.CalledProcessError) as error:
            self.run_generator("--language", "en-us", "--include-trailer")
        self.assertIn("use a Partner Center export", error.exception.stderr)
        self.assertFalse((self.root / "import" / "en-us").exists())

    def test_trailer_batch_fails_before_writing_if_any_asset_missing(self):
        trailers = self.root / "import" / "trailers"
        trailers.mkdir(parents=True)
        for suffix in (".mp4", ".png"):
            (trailers / f"flow-en-us{suffix}").write_bytes(b"trailer")
        with self.export.open("a", encoding="utf-8", newline="") as file:
            writer = csv.writer(file)
            for i, field in enumerate(("Trailer1", "TrailerThumbnail1", "TrailerTitle1")):
                writer.writerow([field, str(i + 30), "Text" if field == "TrailerTitle1" else "Image", ""]
                                + [""] * len(LANGS))
        with self.assertRaises(subprocess.CalledProcessError) as error:
            self.run_generator("--languages", "en-us", "ar", "--include-trailer")
        self.assertIn("missing trailer asset", error.exception.stderr)
        self.assertFalse((self.root / "import" / "en-us").exists())

    def test_trailer_import_is_localized_and_preserves_other_trailer_slots(self):
        folder = self.root / "import" / "trailers"
        folder.mkdir(parents=True)
        for lang in LANGS:
            for suffix in (".mp4", ".png"):
                (folder / f"flow-{lang}{suffix}").write_bytes(b"fixture")
        with self.export.open("a", encoding="utf-8", newline="") as file:
            writer = csv.writer(file)
            for i, field in enumerate(("Trailer1", "TrailerThumbnail1", "TrailerTitle1", "Trailer2")):
                writer.writerow([field, str(1000+i), "Text" if field == "TrailerTitle1" else "Image", ""]
                                + ["https://example.test/keep"] * len(LANGS))
        self.run_generator("--trailers-only")
        with (folder / "listing-import.csv").open(encoding="utf-8-sig", newline="") as file:
            rows = {r["Field"]: r for r in csv.DictReader(file)}
        self.assertEqual(set(rows), {"Trailer1", "TrailerThumbnail1", "TrailerTitle1", "Trailer2"})
        self.assertEqual(len({rows["TrailerTitle1"][lang] for lang in LANGS}), len(LANGS))
        for lang in LANGS:
            self.assertEqual(rows["Trailer1"][lang], f"trailers/flow-{lang}.mp4")
            self.assertEqual(rows["TrailerThumbnail1"][lang], f"trailers/flow-{lang}.png")
            self.assertEqual(rows["Trailer2"][lang], "https://example.test/keep")
        (folder / "flow-ja.png").unlink()
        with self.assertRaises(subprocess.CalledProcessError) as error:
            self.run_generator("--trailers-only")
        self.assertIn("missing trailer asset", error.exception.stderr)

    def test_all_in_one_includes_every_localized_listing_and_trailer(self):
        codes = ["en", "ar", "zh_CN", "fr", "de", "hi", "id", "ja", "ko", "pt_BR", "es"]
        names = ["01-overview", "02-media-flyout", "03-taskbar-widget", "04-volume-mixer",
                 "05-lock-keys", "06-peripherals", "07-now-playing", "08-personalize"]
        for code in codes:
            for name in names:
                shot = self.root / "screenshots" / "showcase" / code / f"{name}.png"
                shot.parent.mkdir(parents=True, exist_ok=True)
                shot.write_bytes(b"image")
        trailers = self.root / "import" / "trailers"
        trailers.mkdir(parents=True)
        for lang in LANGS:
            for suffix in (".mp4", ".png"):
                (trailers / f"flow-{lang}{suffix}").write_bytes(b"trailer")
        with self.export.open("a", encoding="utf-8", newline="") as file:
            writer = csv.writer(file)
            for i in range(2, 9):
                writer.writerow([f"DesktopScreenshot{i}", str(i + 10), "Image", ""] + [""] * len(LANGS))
            for i, field in enumerate(("Trailer1", "TrailerThumbnail1", "TrailerTitle1", "Trailer2")):
                writer.writerow([field, str(i + 30), "Text" if field == "TrailerTitle1" else "Image", ""]
                                + ["https://example.test/keep"] * len(LANGS))
        (trailers / "flow-ja.png").unlink()
        with self.assertRaises(subprocess.CalledProcessError):
            self.run_generator("--all-in-one")
        package = self.root / "import" / "all-listings"
        self.assertFalse(package.exists())
        (trailers / "flow-ja.png").write_bytes(b"cover")
        self.run_generator("--all-in-one")
        with (package / "listing-import.csv").open(encoding="utf-8-sig", newline="") as file:
            rows = {r["Field"]: r for r in csv.DictReader(file)}
        self.assertEqual(len(list(package.iterdir())), 111)
        for lang in LANGS:
            self.assertEqual(rows["Trailer1"][lang], f"all-listings/flow-{lang}.mp4")
            self.assertEqual(rows["TrailerThumbnail1"][lang], f"all-listings/flow-{lang}.png")
            self.assertTrue(rows["TrailerTitle1"][lang].startswith("MediaFlyouts"))
            self.assertEqual(rows["Trailer2"][lang], "https://example.test/keep")
            for i in range(1, 9):
                self.assertTrue((self.root / "import" / rows[f"DesktopScreenshot{i}"][lang]).is_file())
            self.assertIn("Discord", rows["ReleaseNotes"][lang])
        self.assertTrue(all(not rows["DesktopScreenshot9"][lang] for lang in LANGS))


if __name__ == "__main__":
    unittest.main()
