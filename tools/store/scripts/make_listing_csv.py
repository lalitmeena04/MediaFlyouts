"""Builds separate Partner Center listing imports for each language.

Reads the exported CSV (structure, IDs, screenshot URLs), refreshes all
localized text, and writes one package per language under
tools/store/import/<language>/. Each package contains a listing-import.csv and
only that language's screenshot files. Upload one language folder at a time.

    python tools\\store\\scripts\\make_listing_csv.py listingData-<app>-<submission>.csv
    python tools\\store\\scripts\\make_listing_csv.py listingData-<app>-<submission>.csv --replace-screenshots
    python tools\\store\\scripts\\make_listing_csv.py listingData-<app>-<submission>.csv --screenshots-only
    python tools\\store\\scripts\\make_listing_csv.py listingData-<app>-<submission>.csv --language de-de
    python tools\\store\\scripts\\make_listing_csv.py listingData-<app>-<submission>.csv --trailers-only
    python tools\\store\\scripts\\make_listing_csv.py listingData-<app>-<submission>.csv --all-in-one
    python tools\\store\\scripts\\make_listing_csv.py listingData-<app>-<submission>.csv --include-trailer --replace-screenshots

Each language gets the same eight localized showcase screenshots. Image cells include the
package folder name; a bare file name fails the import.

A normal run rewrites the text fields and fills only the screenshot slots
that hold no image yet for the selected language; a URL means the image is
already on Partner Center and stays. --replace-screenshots also puts the
screenshot files into every slot for that language; use it for a release that
changed the screenshots. --screenshots-only replaces the screenshots and
their captions and leaves all other text as exported. Empty image cells for
other languages prevent those screenshots from being included in this import.
The language folders are committed as a fallback.

--include-trailer also includes each language's video and thumbnail. Its
CSV omits other language columns. Partner Center behavior for omitted
languages must be checked before importing all folders.
"""
import argparse
import csv
import json
import re
import shutil
import sys
from pathlib import Path

parser = argparse.ArgumentParser(description="Builds the Partner Center listing import for all languages.")
parser.add_argument("export", type=Path, help="CSV from Partner Center: Store listings > Export listings")
parser.add_argument("--replace-screenshots", action="store_true",
                    help="put the screenshot files into every slot, also where Partner Center already has an image")
parser.add_argument("--screenshots-only", action="store_true",
                    help="replace screenshots and localized captions; keep other text as exported")
parser.add_argument("--trailers-only", action="store_true",
                    help="prepare one trailer-only import with all localized films, covers and titles")
parser.add_argument("--all-in-one", action="store_true",
                    help="prepare one import containing all listings, screenshots and localized trailers")
parser.add_argument("--include-trailer", action="store_true",
                    help="include localized trailers and omit other language columns (verify with Partner Center first)")
language_group = parser.add_mutually_exclusive_group()
language_group.add_argument("--language", metavar="CODE",
                            help="generate one package for a Partner Center language code, e.g. de-de")
language_group.add_argument("--languages", nargs="+", metavar="CODE", default=[],
                            help="generate packages for these Partner Center language codes; default: all")
ARGS = parser.parse_args()
if ARGS.trailers_only and (ARGS.language or ARGS.languages or ARGS.screenshots_only or ARGS.replace_screenshots):
    parser.error("--trailers-only prepares all languages and cannot be combined with screenshot or language options")
if ARGS.all_in_one and (ARGS.trailers_only or ARGS.language or ARGS.languages or ARGS.screenshots_only):
    parser.error("--all-in-one requires all languages and cannot be combined with partial import options")
if ARGS.include_trailer and (ARGS.trailers_only or ARGS.all_in_one or ARGS.screenshots_only):
    parser.error("--include-trailer cannot be combined with other partial import modes")
REPLACE_SHOTS = ARGS.replace_screenshots or ARGS.screenshots_only

SRC = ARGS.export
HERE = Path(__file__).resolve().parent.parent
SHOTS = HERE / "screenshots"
OUT_ROOT = HERE / "import"

# Column order in the export. Keys are the Partner Center language codes.
LANGS = ["en-us", "ar", "zh-hans", "fr-fr", "de-de", "hi", "id", "ja", "ko", "pt-br", "es-es"]
SELECTED_LANGS = [ARGS.language] if ARGS.language else (ARGS.languages or LANGS)
unknown = [l for l in SELECTED_LANGS if l not in LANGS]
if unknown:
    sys.exit(f"unknown language codes {unknown}; use: {' '.join(LANGS)}")
# Partner Center code -> app language code used in the screenshot file names.
SHOT_LANG = {"en-us": "en", "ar": "ar", "zh-hans": "zh_CN", "fr-fr": "fr", "de-de": "de", "hi": "hi",
             "id": "id", "ja": "ja", "ko": "ko", "pt-br": "pt_BR", "es-es": "es"}

# Desktop screenshot slots in listing order, relative to tools/store/screenshots.
# "{lang}" is the app language code. The Store shows at most 10.
POSTER_DIR = "showcase"
SCREENSHOTS = [
    POSTER_DIR + "/{lang}/01-overview.png",
    POSTER_DIR + "/{lang}/02-media-flyout.png",
    POSTER_DIR + "/{lang}/03-taskbar-widget.png",
    POSTER_DIR + "/{lang}/04-volume-mixer.png",
    POSTER_DIR + "/{lang}/05-lock-keys.png",
    POSTER_DIR + "/{lang}/06-peripherals.png",
    POSTER_DIR + "/{lang}/07-now-playing.png",
    POSTER_DIR + "/{lang}/08-personalize.png",
]
DASHBOARD_SCREENSHOT_INDEX = 8
# App language code -> poster name -> headline, subtitle.
POSTER_TEXT = json.loads((HERE / "showcase" / "captions.json").read_text(encoding="utf-8"))
TRAILER_TITLES = {
    "en-us": "Stay in the flow", "ar": "حافظ على تركيزك", "zh-hans": "专注当下，保持节奏",
    "fr-fr": "Gardez le rythme", "de-de": "Bleib im Rhythmus", "hi": "अपनी लय बनाए रखें",
    "id": "Tetap fokus", "ja": "作業の流れを止めずに", "ko": "흐름을 이어 가세요",
    "pt-br": "Siga no seu ritmo", "es-es": "Sigue a tu ritmo",
}


def import_name(shot: Path) -> str:
    """File name in the import folder. The folder is flat, so the path is joined."""
    return "-".join(shot.relative_to(SHOTS).parts)


def caption_for(index: int, lang: str) -> str:
    """Caption of a screenshot slot. Empty for a slot that is not used."""
    if index >= len(SCREENSHOTS):
        return ""
    shot = Path(SCREENSHOTS[index])
    return POSTER_TEXT[SHOT_LANG[lang]][shot.stem]["headline"]

# ---------------------------------------------------------------- content ---
# One entry per language. Lists keep the same order as English.

T = {}

T["en-us"] = dict(
    Title="Media Flyouts",
    ShortDescription="Fluent-style media, volume, lock-key and battery flyouts for Windows, plus a taskbar now-playing widget with a live visualizer.",
    Description="""Media Flyouts replaces the dated Windows media and volume pop-ups with Fluent-style flyouts and adds a compact now-playing widget to your taskbar.

MEDIA FLYOUT
Album art, title, artist, transport controls, repeat and shuffle, and a draggable seekbar. Appears on media and volume keys while something is playing. Choose compact or centered layouts, or pin it on screen.

VOLUME FLYOUT AND MIXER
Replaces the native volume overlay, follows your default output device, and expands into a per-app mixer with the real app icons. A standalone Volume Mixer window is one click away in the tray menu.

TASKBAR WIDGET
A now-playing readout docked next to the system tray, with optional transport controls, a Pause all / Play all button, marquee titles and a live audio visualizer in four styles. It reads the taskbar beside it and switches between light and dark text, so it stays readable over any wallpaper. Scroll over it to switch between media sources.

PERIPHERAL BATTERY
Battery rings for wireless mice, keyboards, headsets and controllers over Bluetooth, Bluetooth LE, Google Fast Pair, DualSense, Razer, Logitech and Jabra. Flyouts on connect, disconnect, charging and low battery.

ALSO
- Lock-key flyout for Caps, Num, Scroll and Insert
- Now Playing flyout when the track changes
- Charger flyout on plug in and unplug
- Light, dark or system theme; accent from the system or from album art
- App filtering: whitelist or blacklist which players may show flyouts
- Hidden automatically over fullscreen apps
- Eleven languages, switched without a restart
- Settings backup and restore

The optional Pro Discord widget shows your voice channel and participants, with optional voice controls.

PRIVACY
No MediaFlyouts account, telemetry or ads. Optional features can use the network. Settings stay in a local file you can export, import or delete.

Media Flyouts runs in the tray and starts with Windows if you want it to. Open the dashboard from the tray icon to configure every flyout, position, duration and monitor.""",
    Pro="""MEDIA FLYOUTS PRO
The app is free. Pro features include: the audio visualizer, the per-app volume mixer, peripheral battery (widget, flyout and low-battery notification), Now Playing styles, media widget options and the Discord voice widget. Everything else is free forever. Every new install gets a 15-day trial of Pro; after that a one-time in-app purchase of MediaFlyouts Pro (about USD 2.69, shown in your local currency) unlocks it for good on every PC you sign in to. No subscription. If you bought Media Flyouts while it was a paid app, you already own Pro.""",
    PrivacyHeading="PRIVACY",
    ReleaseNotes="""- Discord voice widget. Under Taskbar Widget > Discord Widget, connect Discord to see your voice channel, participants and speaking status. This widget is a Pro feature.
- Optional voice controls. Enable voice controls in the Discord Widget settings to mute, deafen or leave your channel, and mute other participants locally.
- Clearer browser names. With the updated browser extension, the media widget can show the website name instead of just the browser.
- Browser connection setup. The Store version now registers its browser connection outside the app package. After updating, run Install browser extension again.""",
    Features=[
        "Fluent-style media flyout with album art, seekbar, repeat and shuffle",
        "Volume flyout that replaces the Windows overlay, with a per-app mixer",
        "Taskbar now-playing widget with transport controls and Pause all",
        "Live audio visualizer behind the widget, four styles",
        "Widgets adapt their colors to your taskbar and wallpaper",
        "Battery rings for Bluetooth, Fast Pair, DualSense, Razer, Logitech and Jabra devices",
        "Peripheral flyouts on connect, disconnect, charging and low battery",
        "Lock-key, Now Playing and charger flyouts",
        "Light, dark or system theme with system or album-art accent",
        "Eleven languages, switched without a restart",
        "No account, no telemetry, no ads",
    ],
    SearchTerms=["media flyout", "volume flyout", "now playing", "taskbar widget", "audio visualizer", "battery monitor", "volume mixer"],
)

T["de-de"] = dict(
    Title="Media Flyouts",
    ShortDescription="Fluent-Flyouts für Medien, Lautstärke, Feststelltasten und Akku unter Windows, plus ein Taskleisten-Widget mit Live-Visualizer.",
    Description="""Media Flyouts ersetzt die veralteten Medien- und Lautstärke-Pop-ups von Windows durch Flyouts im Fluent-Stil und bringt ein kompaktes Now-Playing-Widget auf die Taskleiste.

MEDIEN-FLYOUT
Albumcover, Titel, Interpret, Wiedergabesteuerung, Wiederholen und Zufallswiedergabe sowie eine ziehbare Fortschrittsleiste. Erscheint bei Medien- und Lautstärketasten, solange etwas läuft. Kompaktes oder zentriertes Layout, oder dauerhaft angeheftet.

LAUTSTÄRKE-FLYOUT UND MIXER
Ersetzt das native Lautstärke-Overlay, folgt dem Standard-Ausgabegerät und klappt zu einem App-Mixer mit den echten App-Symbolen auf. Ein eigenständiges Mixerfenster ist im Tray-Menü einen Klick entfernt.

TASKLEISTEN-WIDGET
Eine Now-Playing-Anzeige neben dem Infobereich, mit optionaler Wiedergabesteuerung, einer Taste für Alle pausieren / Alle abspielen, Laufschrift für lange Titel und einem Live-Audio-Visualizer in vier Stilen. Das Widget liest die Taskleiste daneben und wechselt zwischen heller und dunkler Schrift, damit es auf jedem Hintergrund lesbar bleibt. Scrollen über dem Widget wechselt zwischen Medienquellen.

AKKU VON PERIPHERIEGERÄTEN
Akkuringe für kabellose Mäuse, Tastaturen, Headsets und Controller über Bluetooth, Bluetooth LE, Google Fast Pair, DualSense, Razer, Logitech und Jabra. Flyouts bei Verbinden, Trennen, Laden und niedrigem Akkustand.

AUSSERDEM
- Flyout für Feststell-, Num-, Rollen- und Einfg-Taste
- Now-Playing-Flyout beim Titelwechsel
- Ladegerät-Flyout beim Ein- und Ausstecken
- Helles, dunkles oder Systemdesign; Akzentfarbe vom System oder vom Albumcover
- App-Filter: Positiv- oder Negativliste für Player, die Flyouts zeigen dürfen
- Wird über Vollbild-Apps automatisch ausgeblendet
- Elf Sprachen, Wechsel ohne Neustart
- Einstellungen sichern und wiederherstellen

Das optionale Pro-Discord-Widget zeigt deinen Sprachkanal und die Teilnehmer mit optionaler Sprachsteuerung.

DATENSCHUTZ
Kein MediaFlyouts-Konto, keine Telemetrie, keine Werbung. Optionale Funktionen können das Netzwerk nutzen. Einstellungen bleiben in einer lokalen Datei, die du exportieren, importieren oder löschen kannst.

Media Flyouts läuft im Tray und startet auf Wunsch mit Windows. Über das Tray-Symbol öffnest du das Dashboard und konfigurierst jedes Flyout, Position, Dauer und Monitor.""",
    Pro="""MEDIA FLYOUTS PRO
Die App ist kostenlos. Zu den Pro-Funktionen gehören: der Audio-Visualizer, der Lautstärkemixer pro App, der Peripherie-Akku (Widget, Flyout und Warnung bei niedrigem Akku), die Now-Playing-Stile, die Optionen des Medien-Widgets und das Discord-Sprachwidget. Alles andere bleibt dauerhaft kostenlos. Jede Neuinstallation erhält 15 Tage Pro zum Testen; danach schaltet ein einmaliger In-App-Kauf von MediaFlyouts Pro (etwa 2,49 €, in deiner Währung angezeigt) alles dauerhaft frei, auf jedem PC mit deinem Konto. Kein Abo. Wer Media Flyouts als Bezahl-App gekauft hat, besitzt Pro bereits.""",
    PrivacyHeading="DATENSCHUTZ",
    ReleaseNotes="""- Discord-Sprachwidget. Verbinde Discord unter Taskleisten-Widget > Discord-Widget, um deinen Sprachkanal, Teilnehmer und Sprechstatus zu sehen. Das Widget ist eine Pro-Funktion.
- Optionale Sprachsteuerung. Aktiviere sie in den Discord-Widget-Einstellungen, um dich stumm oder taub zu schalten, den Kanal zu verlassen oder andere lokal stummzuschalten.
- Klarere Browsernamen. Mit der aktualisierten Browsererweiterung kann das Medien-Widget statt nur des Browsers den Namen der Website anzeigen.
- Browserverbindung. Die Store-Version registriert die Verbindung nun außerhalb des App-Pakets. Führe nach dem Update „Browsererweiterung installieren“ erneut aus.""",
    Features=[
        "Medien-Flyout im Fluent-Stil mit Albumcover, Fortschrittsleiste, Wiederholen und Zufall",
        "Lautstärke-Flyout, das das Windows-Overlay ersetzt, mit App-Mixer",
        "Now-Playing-Widget in der Taskleiste mit Wiedergabesteuerung und Alle pausieren",
        "Live-Audio-Visualizer hinter dem Widget, vier Stile",
        "Widgets passen ihre Farben an Taskleiste und Hintergrund an",
        "Akkuringe für Bluetooth-, Fast-Pair-, DualSense-, Razer-, Logitech- und Jabra-Geräte",
        "Peripherie-Flyouts bei Verbinden, Trennen, Laden und niedrigem Akku",
        "Flyouts für Feststelltasten, Now Playing und Ladegerät",
        "Helles, dunkles oder Systemdesign mit System- oder Albumcover-Akzent",
        "Elf Sprachen, Wechsel ohne Neustart",
        "Kein Konto, keine Telemetrie, keine Werbung",
    ],
    SearchTerms=["medien flyout", "lautstärke flyout", "now playing", "taskleisten widget", "audio visualizer", "akku anzeige", "lautstärkemixer"],
)

T["fr-fr"] = dict(
    Title="Media Flyouts",
    ShortDescription="Flyouts de style Fluent pour les médias, le volume, les touches de verrouillage et la batterie sous Windows, plus un widget de barre des tâches avec visualiseur.",
    Description="""Media Flyouts remplace les pop-ups vieillissants de Windows pour les médias et le volume par des flyouts de style Fluent et ajoute un widget compact « En lecture » à votre barre des tâches.

FLYOUT MÉDIA
Pochette, titre, artiste, commandes de lecture, répétition et lecture aléatoire, et une barre de progression que l'on peut faire glisser. Apparaît sur les touches média et volume tant que quelque chose est en lecture. Disposition compacte ou centrée, ou épinglé à l'écran.

FLYOUT VOLUME ET MIXEUR
Remplace l'overlay de volume natif, suit votre périphérique de sortie par défaut et se déploie en mixeur par application avec les vraies icônes des applications. Une fenêtre de mixeur indépendante est à un clic dans le menu de la zone de notification.

WIDGET DE BARRE DES TÂCHES
Un affichage « En lecture » ancré à côté de la zone de notification, avec commandes de lecture optionnelles, un bouton Tout mettre en pause / Tout lire, des titres défilants et un visualiseur audio en direct en quatre styles. Il lit la barre des tâches à côté de lui et bascule entre texte clair et foncé pour rester lisible sur n'importe quel fond d'écran. Faites défiler dessus pour changer de source média.

BATTERIE DES PÉRIPHÉRIQUES
Anneaux de batterie pour souris, claviers, casques et manettes sans fil via Bluetooth, Bluetooth LE, Google Fast Pair, DualSense, Razer, Logitech et Jabra. Flyouts à la connexion, à la déconnexion, en charge et en batterie faible.

ET AUSSI
- Flyout pour Verr Maj, Verr Num, Arrêt défil et Inser
- Flyout « En lecture » au changement de piste
- Flyout chargeur au branchement et au débranchement
- Thème clair, sombre ou système ; accent du système ou de la pochette
- Filtrage des applications : liste blanche ou noire des lecteurs autorisés à afficher des flyouts
- Masqué automatiquement par-dessus les applications plein écran
- Onze langues, changement sans redémarrage
- Sauvegarde et restauration des réglages

Le widget Discord Pro facultatif affiche votre salon vocal et ses participants, avec des commandes vocales facultatives.

CONFIDENTIALITÉ
Pas de compte MediaFlyouts, de télémétrie ni de publicité. Les fonctions facultatives peuvent utiliser le réseau. Les réglages restent dans un fichier local que vous pouvez exporter, importer ou supprimer.

Media Flyouts tourne dans la zone de notification et démarre avec Windows si vous le souhaitez. Ouvrez le tableau de bord depuis l'icône pour configurer chaque flyout, sa position, sa durée et son écran.""",
    Pro="""MEDIA FLYOUTS PRO
L'application est gratuite. Les fonctions Pro comprennent : le visualiseur audio, le mixeur de volume par application, la batterie des périphériques (widget, flyout et alerte de batterie faible), les styles Lecture en cours, les options du widget média et le widget vocal Discord. Tout le reste reste gratuit pour toujours. Chaque nouvelle installation profite de 15 jours d'essai de Pro ; ensuite un achat unique de MediaFlyouts Pro (environ 2,49 €, affiché dans votre devise) le débloque définitivement sur tous vos PC. Sans abonnement. Si vous avez acheté Media Flyouts quand l'application était payante, vous possédez déjà Pro.""",
    PrivacyHeading="CONFIDENTIALITÉ",
    ReleaseNotes="""- Widget vocal Discord. Dans Widget de barre des tâches > Widget Discord, connectez Discord pour voir votre salon vocal, ses participants et qui parle. Ce widget est une fonction Pro.
- Commandes vocales facultatives. Activez-les dans les réglages du widget Discord pour couper votre micro ou le son, quitter le salon ou couper localement le son d'autres participants.
- Noms de navigateur plus clairs. Avec l'extension mise à jour, le widget multimédia peut afficher le nom du site plutôt que seulement celui du navigateur.
- Connexion au navigateur. La version Store enregistre désormais la connexion hors du package de l'application. Après la mise à jour, relancez l'installation de l'extension du navigateur.""",
    Features=[
        "Flyout média de style Fluent avec pochette, barre de progression, répétition et aléatoire",
        "Flyout volume qui remplace l'overlay Windows, avec mixeur par application",
        "Widget « En lecture » dans la barre des tâches avec commandes et Tout mettre en pause",
        "Visualiseur audio en direct derrière le widget, quatre styles",
        "Les widgets adaptent leurs couleurs à la barre des tâches et au fond d'écran",
        "Anneaux de batterie pour appareils Bluetooth, Fast Pair, DualSense, Razer, Logitech et Jabra",
        "Flyouts périphériques à la connexion, déconnexion, charge et batterie faible",
        "Flyouts touches de verrouillage, En lecture et chargeur",
        "Thème clair, sombre ou système avec accent système ou pochette",
        "Onze langues, changement sans redémarrage",
        "Pas de compte, pas de télémétrie, pas de publicité",
    ],
    SearchTerms=["flyout média", "flyout volume", "en lecture", "widget barre des tâches", "visualiseur audio", "batterie périphérique", "mixeur volume"],
)

T["es-es"] = dict(
    Title="Media Flyouts",
    ShortDescription="Flyouts de estilo Fluent para multimedia, volumen, teclas de bloqueo y batería en Windows, más un widget de barra de tareas con visualizador en vivo.",
    Description="""Media Flyouts sustituye los anticuados avisos de multimedia y volumen de Windows por flyouts de estilo Fluent y añade un widget compacto de reproducción a la barra de tareas.

FLYOUT MULTIMEDIA
Carátula, título, artista, controles de reproducción, repetir y aleatorio, y una barra de progreso arrastrable. Aparece con las teclas multimedia y de volumen mientras algo suena. Diseño compacto o centrado, o fijado en pantalla.

FLYOUT DE VOLUMEN Y MEZCLADOR
Sustituye la superposición de volumen nativa, sigue tu dispositivo de salida predeterminado y se despliega en un mezclador por aplicación con los iconos reales. Una ventana de mezclador independiente está a un clic en el menú de la bandeja.

WIDGET DE BARRA DE TAREAS
Un indicador de reproducción anclado junto al área de notificación, con controles opcionales, un botón Pausar todo / Reproducir todo, títulos en marquesina y un visualizador de audio en vivo con cuatro estilos. Lee la barra de tareas a su lado y alterna entre texto claro y oscuro para seguir siendo legible sobre cualquier fondo. Desplázate sobre él para cambiar de fuente multimedia.

BATERÍA DE PERIFÉRICOS
Anillos de batería para ratones, teclados, auriculares y mandos inalámbricos por Bluetooth, Bluetooth LE, Google Fast Pair, DualSense, Razer, Logitech y Jabra. Flyouts al conectar, desconectar, cargar y con batería baja.

ADEMÁS
- Flyout para Bloq Mayús, Bloq Num, Bloq Despl e Insert
- Flyout de reproducción al cambiar de pista
- Flyout de cargador al conectar y desconectar
- Tema claro, oscuro o del sistema; acento del sistema o de la carátula
- Filtro de aplicaciones: lista blanca o negra de reproductores que pueden mostrar flyouts
- Se oculta automáticamente sobre aplicaciones a pantalla completa
- Once idiomas, cambio sin reiniciar
- Copia de seguridad y restauración de ajustes

El widget opcional de Discord Pro muestra tu canal de voz y sus participantes, con controles de voz opcionales.

PRIVACIDAD
Sin cuenta de MediaFlyouts, telemetría ni anuncios. Las funciones opcionales pueden usar la red. Los ajustes se guardan en un archivo local que puedes exportar, importar o borrar.

Media Flyouts se ejecuta en la bandeja y arranca con Windows si lo deseas. Abre el panel desde el icono de la bandeja para configurar cada flyout, posición, duración y monitor.""",
    Pro="""MEDIA FLYOUTS PRO
La aplicación es gratuita. Las funciones Pro incluyen: el visualizador de audio, el mezclador de volumen por aplicación, la batería de periféricos (widget, flyout y aviso de batería baja), los estilos de Reproduciendo, las opciones del widget multimedia y el widget de voz de Discord. Todo lo demás es gratis para siempre. Cada instalación nueva tiene 15 días de prueba de Pro; después, una compra única de MediaFlyouts Pro (unos 2,49 €, en tu moneda) lo desbloquea para siempre en todos tus PC. Sin suscripción. Si compraste Media Flyouts cuando era de pago, ya tienes Pro.""",
    PrivacyHeading="PRIVACIDAD",
    ReleaseNotes="""- Widget de voz de Discord. En Widget de la barra de tareas > Widget de Discord, conecta Discord para ver tu canal de voz, sus participantes y quién habla. Es una función Pro.
- Controles de voz opcionales. Actívalos en los ajustes del widget de Discord para silenciarte, ensordecerte, salir del canal o silenciar a otros participantes solo para ti.
- Nombres de navegador más claros. Con la extensión actualizada, el widget multimedia puede mostrar el nombre del sitio web en lugar de solo el navegador.
- Conexión del navegador. La versión de Store registra ahora la conexión fuera del paquete de la aplicación. Tras actualizar, vuelve a instalar la extensión del navegador.""",
    Features=[
        "Flyout multimedia de estilo Fluent con carátula, barra de progreso, repetir y aleatorio",
        "Flyout de volumen que sustituye la superposición de Windows, con mezclador por aplicación",
        "Widget de reproducción en la barra de tareas con controles y Pausar todo",
        "Visualizador de audio en vivo tras el widget, cuatro estilos",
        "Los widgets adaptan sus colores a la barra de tareas y al fondo",
        "Anillos de batería para dispositivos Bluetooth, Fast Pair, DualSense, Razer, Logitech y Jabra",
        "Flyouts de periféricos al conectar, desconectar, cargar y con batería baja",
        "Flyouts de teclas de bloqueo, reproducción y cargador",
        "Tema claro, oscuro o del sistema con acento del sistema o de la carátula",
        "Once idiomas, cambio sin reiniciar",
        "Sin cuenta, sin telemetría, sin anuncios",
    ],
    SearchTerms=["flyout multimedia", "flyout volumen", "reproduciendo", "widget barra de tareas", "visualizador audio", "batería periféricos", "mezclador volumen"],
)

T["pt-br"] = dict(
    Title="Media Flyouts",
    ShortDescription="Flyouts no estilo Fluent para mídia, volume, teclas de bloqueio e bateria no Windows, mais um widget da barra de tarefas com visualizador ao vivo.",
    Description="""O Media Flyouts substitui os antigos pop-ups de mídia e volume do Windows por flyouts no estilo Fluent e adiciona um widget compacto de reprodução à barra de tarefas.

FLYOUT DE MÍDIA
Capa do álbum, título, artista, controles de reprodução, repetir e aleatório, e uma barra de progresso arrastável. Aparece com as teclas de mídia e volume enquanto algo estiver tocando. Layout compacto ou centralizado, ou fixo na tela.

FLYOUT DE VOLUME E MIXER
Substitui a sobreposição de volume nativa, segue o dispositivo de saída padrão e se expande em um mixer por aplicativo com os ícones reais. Uma janela de mixer independente está a um clique no menu da bandeja.

WIDGET DA BARRA DE TAREFAS
Um indicador de reprodução ao lado da área de notificação, com controles opcionais, um botão Pausar tudo / Tocar tudo, títulos em letreiro e um visualizador de áudio ao vivo em quatro estilos. Ele lê a barra de tarefas ao lado e alterna entre texto claro e escuro para continuar legível sobre qualquer papel de parede. Role sobre ele para trocar de fonte de mídia.

BATERIA DE PERIFÉRICOS
Anéis de bateria para mouses, teclados, headsets e controles sem fio via Bluetooth, Bluetooth LE, Google Fast Pair, DualSense, Razer, Logitech e Jabra. Flyouts ao conectar, desconectar, carregar e com bateria fraca.

E MAIS
- Flyout para Caps Lock, Num Lock, Scroll Lock e Insert
- Flyout de reprodução na troca de faixa
- Flyout de carregador ao conectar e desconectar
- Tema claro, escuro ou do sistema; cor de destaque do sistema ou da capa do álbum
- Filtro de aplicativos: lista de permissão ou bloqueio dos players que podem mostrar flyouts
- Oculto automaticamente sobre aplicativos em tela cheia
- Onze idiomas, troca sem reiniciar
- Backup e restauração das configurações

O widget opcional do Discord Pro mostra seu canal de voz e os participantes, com controles de voz opcionais.

PRIVACIDADE
Sem conta MediaFlyouts, telemetria ou anúncios. Recursos opcionais podem usar a rede. As configurações ficam em um arquivo local que você pode exportar, importar ou excluir.

O Media Flyouts roda na bandeja e inicia com o Windows se você quiser. Abra o painel pelo ícone da bandeja para configurar cada flyout, posição, duração e monitor.""",
    Pro="""MEDIA FLYOUTS PRO
O app é gratuito. Os recursos Pro incluem: o visualizador de áudio, o mixer de volume por aplicativo, a bateria de periféricos (widget, flyout e aviso de bateria fraca), os estilos de Tocando agora, as opções do widget de mídia e o widget de voz do Discord. Todo o resto é grátis para sempre. Cada instalação nova ganha 15 dias de teste do Pro; depois, uma compra única do MediaFlyouts Pro (cerca de R$ 12,90, exibido na sua moeda) libera tudo para sempre em todos os seus PCs. Sem assinatura. Se você comprou o Media Flyouts quando ele era pago, já tem o Pro.""",
    PrivacyHeading="PRIVACIDADE",
    ReleaseNotes="""- Widget de voz do Discord. Em Widget da barra de tarefas > Widget do Discord, conecte o Discord para ver seu canal de voz, os participantes e quem está falando. O widget é um recurso Pro.
- Controles de voz opcionais. Ative-os nas configurações do widget do Discord para silenciar seu microfone, ensurdecer-se, sair do canal ou silenciar outros participantes apenas para você.
- Nomes de navegador mais claros. Com a extensão atualizada, o widget de mídia pode mostrar o nome do site em vez de apenas o navegador.
- Conexão do navegador. A versão da Store agora registra a conexão fora do pacote do aplicativo. Após atualizar, execute novamente a instalação da extensão do navegador.""",
    Features=[
        "Flyout de mídia no estilo Fluent com capa, barra de progresso, repetir e aleatório",
        "Flyout de volume que substitui a sobreposição do Windows, com mixer por aplicativo",
        "Widget de reprodução na barra de tarefas com controles e Pausar tudo",
        "Visualizador de áudio ao vivo atrás do widget, quatro estilos",
        "Os widgets adaptam as cores à barra de tarefas e ao papel de parede",
        "Anéis de bateria para dispositivos Bluetooth, Fast Pair, DualSense, Razer, Logitech e Jabra",
        "Flyouts de periféricos ao conectar, desconectar, carregar e com bateria fraca",
        "Flyouts de teclas de bloqueio, reprodução e carregador",
        "Tema claro, escuro ou do sistema com destaque do sistema ou da capa",
        "Onze idiomas, troca sem reiniciar",
        "Sem conta, sem telemetria, sem anúncios",
    ],
    SearchTerms=["flyout de mídia", "flyout de volume", "tocando agora", "widget barra de tarefas", "visualizador de áudio", "bateria periféricos", "mixer de volume"],
)

T["id"] = dict(
    Title="Media Flyouts",
    ShortDescription="Flyout bergaya Fluent untuk media, volume, tombol kunci, dan baterai di Windows, plus widget taskbar dengan visualizer langsung.",
    Description="""Media Flyouts menggantikan pop-up media dan volume Windows yang usang dengan flyout bergaya Fluent dan menambahkan widget sedang diputar yang ringkas ke taskbar Anda.

FLYOUT MEDIA
Sampul album, judul, artis, kontrol pemutaran, ulangi dan acak, serta bilah pencarian yang bisa digeser. Muncul saat tombol media dan volume ditekan selama ada yang diputar. Pilih tata letak ringkas atau tengah, atau sematkan di layar.

FLYOUT VOLUME DAN MIXER
Menggantikan overlay volume bawaan, mengikuti perangkat keluaran default, dan membuka mixer per aplikasi dengan ikon aplikasi asli. Jendela Volume Mixer terpisah tersedia satu klik dari menu tray.

WIDGET TASKBAR
Tampilan sedang diputar di samping area notifikasi, dengan kontrol pemutaran opsional, tombol Jeda semua / Putar semua, judul berjalan, dan visualizer audio langsung dalam empat gaya. Widget membaca taskbar di sampingnya dan beralih antara teks terang dan gelap agar tetap terbaca di wallpaper apa pun. Gulir di atasnya untuk berpindah sumber media.

BATERAI PERIFERAL
Cincin baterai untuk mouse, keyboard, headset, dan kontroler nirkabel melalui Bluetooth, Bluetooth LE, Google Fast Pair, DualSense, Razer, Logitech, dan Jabra. Flyout saat tersambung, terputus, mengisi daya, dan baterai lemah.

JUGA
- Flyout tombol kunci untuk Caps, Num, Scroll, dan Insert
- Flyout Sedang Diputar saat lagu berganti
- Flyout pengisi daya saat dicolok dan dicabut
- Tema terang, gelap, atau sistem; aksen dari sistem atau sampul album
- Filter aplikasi: daftar putih atau hitam pemutar yang boleh menampilkan flyout
- Otomatis tersembunyi di atas aplikasi layar penuh
- Sebelas bahasa, berganti tanpa mulai ulang
- Cadangkan dan pulihkan pengaturan

Widget Discord Pro opsional menampilkan kanal suara dan pesertanya, dengan kontrol suara opsional.

PRIVASI
Tanpa akun MediaFlyouts, telemetri, atau iklan. Fitur opsional dapat menggunakan jaringan. Pengaturan tersimpan di file lokal yang bisa Anda ekspor, impor, atau hapus.

Media Flyouts berjalan di tray dan dapat dimulai bersama Windows. Buka dasbor dari ikon tray untuk mengatur setiap flyout, posisi, durasi, dan monitor.""",
    Pro="""MEDIA FLYOUTS PRO
Aplikasi ini gratis. Fitur Pro meliputi: visualizer audio, mixer volume per aplikasi, baterai periferal (widget, flyout, dan peringatan baterai lemah), gaya Sedang Diputar, opsi widget media, dan widget suara Discord. Yang lain gratis selamanya. Setiap instalasi baru mendapat uji coba Pro 15 hari; setelah itu pembelian sekali MediaFlyouts Pro (sekitar Rp 39.000, ditampilkan dalam mata uang Anda) membukanya selamanya di semua PC Anda. Tanpa langganan. Jika Anda membeli Media Flyouts saat masih berbayar, Anda sudah memiliki Pro.""",
    PrivacyHeading="PRIVASI",
    ReleaseNotes="""- Widget suara Discord. Di Widget Taskbar > Widget Discord, hubungkan Discord untuk melihat kanal suara, peserta, dan siapa yang berbicara. Widget ini adalah fitur Pro.
- Kontrol suara opsional. Aktifkan di pengaturan Widget Discord untuk membisukan mikrofon atau suara, keluar dari kanal, atau membisukan peserta lain hanya untuk Anda.
- Nama browser lebih jelas. Dengan ekstensi browser terbaru, widget media dapat menampilkan nama situs, bukan hanya nama browser.
- Koneksi browser. Versi Store kini mendaftarkan koneksi di luar paket aplikasi. Setelah memperbarui, jalankan lagi pemasangan ekstensi browser.""",
    Features=[
        "Flyout media bergaya Fluent dengan sampul album, bilah pencarian, ulangi, dan acak",
        "Flyout volume yang menggantikan overlay Windows, dengan mixer per aplikasi",
        "Widget sedang diputar di taskbar dengan kontrol pemutaran dan Jeda semua",
        "Visualizer audio langsung di belakang widget, empat gaya",
        "Widget menyesuaikan warnanya dengan taskbar dan wallpaper",
        "Cincin baterai untuk perangkat Bluetooth, Fast Pair, DualSense, Razer, Logitech, dan Jabra",
        "Flyout periferal saat tersambung, terputus, mengisi daya, dan baterai lemah",
        "Flyout tombol kunci, Sedang Diputar, dan pengisi daya",
        "Tema terang, gelap, atau sistem dengan aksen sistem atau sampul album",
        "Sebelas bahasa, berganti tanpa mulai ulang",
        "Tanpa akun, tanpa telemetri, tanpa iklan",
    ],
    SearchTerms=["flyout media", "flyout volume", "sedang diputar", "widget taskbar", "visualizer audio", "monitor baterai", "mixer volume"],
)

T["ja"] = dict(
    Title="Media Flyouts",
    ShortDescription="Windows 向けの Fluent スタイルのメディア・音量・ロックキー・バッテリー フライアウトと、ライブ ビジュアライザー付きタスクバー ウィジェット。",
    Description="""Media Flyouts は、古い Windows のメディア・音量ポップアップを Fluent スタイルのフライアウトに置き換え、タスクバーにコンパクトな再生中ウィジェットを追加します。

メディア フライアウト
アルバム アート、タイトル、アーティスト、再生コントロール、リピートとシャッフル、ドラッグできるシークバー。再生中にメディア キーや音量キーを押すと表示されます。コンパクト表示や中央揃え、画面へのピン留めも選べます。

音量フライアウトとミキサー
標準の音量オーバーレイを置き換え、既定の出力デバイスに追従し、実際のアプリ アイコン付きのアプリ別ミキサーに展開します。独立した音量ミキサー ウィンドウもトレイ メニューからワンクリックで開けます。

タスクバー ウィジェット
通知領域の隣に表示される再生中インジケーター。オプションの再生コントロール、すべて一時停止 / すべて再生ボタン、長いタイトルのスクロール、4 種類のライブ オーディオ ビジュアライザーを備えています。隣接するタスクバーの色を読み取って明るい文字と暗い文字を切り替えるので、どんな壁紙でも読みやすいままです。ウィジェット上でスクロールするとメディア ソースを切り替えられます。

周辺機器のバッテリー
Bluetooth、Bluetooth LE、Google Fast Pair、DualSense、Razer、Logitech、Jabra に対応したワイヤレス マウス・キーボード・ヘッドセット・コントローラーのバッテリー リング。接続、切断、充電、バッテリー残量低下時にフライアウトを表示します。

その他
- Caps、Num、Scroll、Insert のロックキー フライアウト
- トラック切り替え時の再生中フライアウト
- 電源アダプターの接続・取り外し時のフライアウト
- ライト、ダーク、システム テーマ。アクセント カラーはシステムまたはアルバム アートから
- アプリ フィルター: フライアウトを表示できるプレーヤーをホワイトリストまたはブラックリストで指定
- 全画面アプリの上では自動的に非表示
- 11 言語に対応、再起動なしで切り替え
- 設定のバックアップと復元

任意の Discord Pro ウィジェットには音声チャンネルと参加者が表示され、音声操作も選べます。

プライバシー
MediaFlyouts のアカウント、テレメトリ、広告はありません。任意の機能でネットワークを使用する場合があります。設定はローカル ファイルに保存され、エクスポート、インポート、削除ができます。

Media Flyouts はトレイに常駐し、必要なら Windows と一緒に起動します。トレイ アイコンからダッシュボードを開いて、各フライアウトの位置、表示時間、モニターを設定できます。""",
    Pro="""MEDIA FLYOUTS PRO
アプリは無料です。プロ版の機能：オーディオビジュアライザー、アプリ別音量ミキサー、周辺機器のバッテリー（ウィジェット、フライアウト、残量低下の通知）、再生中スタイル、メディアウィジェットのオプション、Discord 音声ウィジェット。それ以外はずっと無料です。新規インストールでは 15 日間プロ版をすべて試せます。その後は MediaFlyouts Pro のアプリ内買い切り（約 ¥400、お住まいの通貨で表示）で、同じアカウントのすべての PC で永久に利用できます。サブスクリプションはありません。有料アプリだった頃に Media Flyouts を購入した方は、すでにプロ版をお持ちです。""",
    PrivacyHeading="プライバシー",
    ReleaseNotes="""- Discord 音声ウィジェット。［タスクバー ウィジェット］>［Discord ウィジェット］で Discord を接続すると、音声チャンネル、参加者、発話状態を確認できます。このウィジェットは Pro 機能です。
- 任意の音声操作。Discord ウィジェットの設定で音声操作を有効にすると、自分のミュートやスピーカーのオフ、チャンネル退出、他の参加者のローカルミュートができます。
- ブラウザー名をわかりやすく表示。更新されたブラウザー拡張機能を使うと、メディアウィジェットにブラウザー名だけでなくサイト名を表示できます。
- ブラウザー接続の設定。Store 版では接続情報をアプリ パッケージの外に登録します。更新後、ブラウザー拡張機能のインストールをもう一度実行してください。""",
    Features=[
        "アルバム アート、シークバー、リピート、シャッフル付きの Fluent スタイル メディア フライアウト",
        "Windows のオーバーレイを置き換える音量フライアウトとアプリ別ミキサー",
        "再生コントロールとすべて一時停止を備えたタスクバー再生中ウィジェット",
        "ウィジェット背面のライブ オーディオ ビジュアライザー、4 種類のスタイル",
        "ウィジェットはタスクバーと壁紙に合わせて色を自動調整",
        "Bluetooth、Fast Pair、DualSense、Razer、Logitech、Jabra 機器のバッテリー リング",
        "接続、切断、充電、残量低下時の周辺機器フライアウト",
        "ロックキー、再生中、電源アダプターのフライアウト",
        "ライト・ダーク・システム テーマ、システムまたはアルバム アートのアクセント",
        "11 言語、再起動なしで切り替え",
        "アカウント不要、テレメトリなし、広告なし",
    ],
    SearchTerms=["メディア フライアウト", "音量 フライアウト", "再生中", "タスクバー ウィジェット", "オーディオ ビジュアライザー", "バッテリー モニター", "音量ミキサー"],
)

T["ko"] = dict(
    Title="Media Flyouts",
    ShortDescription="Windows용 Fluent 스타일 미디어·볼륨·잠금 키·배터리 플라이아웃과 라이브 시각화가 있는 작업 표시줄 위젯.",
    Description="""Media Flyouts는 오래된 Windows 미디어·볼륨 팝업을 Fluent 스타일 플라이아웃으로 바꾸고 작업 표시줄에 간결한 지금 재생 중 위젯을 추가합니다.

미디어 플라이아웃
앨범 아트, 제목, 아티스트, 재생 컨트롤, 반복과 셔플, 드래그할 수 있는 탐색 바. 재생 중에 미디어 키나 볼륨 키를 누르면 나타납니다. 간결한 레이아웃이나 가운데 정렬을 선택하거나 화면에 고정할 수 있습니다.

볼륨 플라이아웃과 믹서
기본 볼륨 오버레이를 대체하고 기본 출력 장치를 따라가며 실제 앱 아이콘이 있는 앱별 믹서로 펼쳐집니다. 독립된 볼륨 믹서 창은 트레이 메뉴에서 한 번의 클릭으로 열립니다.

작업 표시줄 위젯
알림 영역 옆에 고정되는 지금 재생 중 표시기. 선택적 재생 컨트롤, 모두 일시 정지 / 모두 재생 버튼, 흐르는 제목, 네 가지 스타일의 라이브 오디오 시각화를 제공합니다. 옆의 작업 표시줄을 읽어 밝은 글자와 어두운 글자를 전환하므로 어떤 배경에서도 잘 보입니다. 위젯 위에서 스크롤하면 미디어 소스를 전환합니다.

주변기기 배터리
Bluetooth, Bluetooth LE, Google Fast Pair, DualSense, Razer, Logitech, Jabra를 통한 무선 마우스, 키보드, 헤드셋, 컨트롤러의 배터리 링. 연결, 연결 해제, 충전, 배터리 부족 시 플라이아웃을 표시합니다.

그 외
- Caps, Num, Scroll, Insert 잠금 키 플라이아웃
- 트랙이 바뀔 때 지금 재생 중 플라이아웃
- 충전기를 꽂거나 뺄 때 플라이아웃
- 라이트, 다크, 시스템 테마. 강조 색은 시스템 또는 앨범 아트에서
- 앱 필터: 플라이아웃을 표시할 수 있는 플레이어를 허용 목록 또는 차단 목록으로 지정
- 전체 화면 앱 위에서는 자동으로 숨김
- 11개 언어, 다시 시작 없이 전환
- 설정 백업 및 복원

선택 사항인 Discord Pro 위젯은 음성 채널과 참가자를 표시하며 음성 제어도 선택할 수 있습니다.

개인정보
MediaFlyouts 계정, 원격 분석, 광고가 없습니다. 선택 기능은 네트워크를 사용할 수 있습니다. 설정은 내보내기, 가져오기, 삭제할 수 있는 로컬 파일에 저장됩니다.

Media Flyouts는 트레이에서 실행되며 원하면 Windows와 함께 시작합니다. 트레이 아이콘에서 대시보드를 열어 모든 플라이아웃의 위치, 표시 시간, 모니터를 설정하세요.""",
    Pro="""MEDIA FLYOUTS PRO
앱은 무료입니다. 프로 기능은 다음과 같습니다: 오디오 시각화, 앱별 볼륨 믹서, 주변기기 배터리(위젯, 플라이아웃, 배터리 부족 알림), 지금 재생 중 스타일, 미디어 위젯 옵션, Discord 음성 위젯. 나머지는 영구 무료입니다. 새로 설치하면 15일 동안 프로를 체험할 수 있고, 이후 MediaFlyouts Pro를 앱 내에서 1회 구매(약 ₩3,500, 현지 통화로 표시)하면 같은 계정의 모든 PC에서 영구히 사용할 수 있습니다. 구독 없음. 유료 앱이던 시절에 Media Flyouts를 구매했다면 이미 프로를 보유하고 있습니다.""",
    PrivacyHeading="개인정보",
    ReleaseNotes="""- Discord 음성 위젯. 작업 표시줄 위젯 > Discord 위젯에서 Discord를 연결하면 음성 채널, 참가자와 발언 상태를 볼 수 있습니다. 이 위젯은 Pro 기능입니다.
- 선택적 음성 제어. Discord 위젯 설정에서 음성 제어를 켜면 마이크와 소리를 끄거나 채널을 나가고 다른 참가자를 나에게만 음소거할 수 있습니다.
- 더 명확한 브라우저 이름. 업데이트된 브라우저 확장 프로그램을 사용하면 미디어 위젯에 브라우저뿐 아니라 웹사이트 이름도 표시할 수 있습니다.
- 브라우저 연결 설정. Store 버전은 이제 앱 패키지 밖에 브라우저 연결을 등록합니다. 업데이트 후 브라우저 확장 프로그램 설치를 다시 실행하세요.""",
    Features=[
        "앨범 아트, 탐색 바, 반복, 셔플이 있는 Fluent 스타일 미디어 플라이아웃",
        "Windows 오버레이를 대체하는 볼륨 플라이아웃과 앱별 믹서",
        "재생 컨트롤과 모두 일시 정지가 있는 작업 표시줄 지금 재생 중 위젯",
        "위젯 뒤의 라이브 오디오 시각화, 네 가지 스타일",
        "작업 표시줄과 배경에 맞춰 색을 바꾸는 위젯",
        "Bluetooth, Fast Pair, DualSense, Razer, Logitech, Jabra 기기의 배터리 링",
        "연결, 연결 해제, 충전, 배터리 부족 시 주변기기 플라이아웃",
        "잠금 키, 지금 재생 중, 충전기 플라이아웃",
        "시스템 또는 앨범 아트 강조 색의 라이트·다크·시스템 테마",
        "11개 언어, 다시 시작 없이 전환",
        "계정 없음, 원격 분석 없음, 광고 없음",
    ],
    SearchTerms=["미디어 플라이아웃", "볼륨 플라이아웃", "지금 재생 중", "작업 표시줄 위젯", "오디오 시각화", "배터리 모니터", "볼륨 믹서"],
)

T["zh-hans"] = dict(
    Title="Media Flyouts",
    ShortDescription="面向 Windows 的 Fluent 风格媒体、音量、锁定键和电量弹出面板，外加带实时可视化的任务栏正在播放小组件。",
    Description="""Media Flyouts 用 Fluent 风格的弹出面板取代 Windows 过时的媒体和音量弹窗，并在任务栏上添加一个紧凑的正在播放小组件。

媒体弹出面板
专辑封面、标题、艺术家、播放控制、重复与随机播放，以及可拖动的进度条。播放期间按下媒体键或音量键即显示。可选紧凑或居中布局，也可固定在屏幕上。

音量弹出面板与混音器
取代系统自带的音量叠加层，跟随默认输出设备，并可展开为带真实应用图标的按应用混音器。独立的音量混音器窗口在托盘菜单中一键打开。

任务栏小组件
停靠在通知区域旁的正在播放显示，可选播放控制、全部暂停 / 全部播放按钮、滚动标题，以及四种样式的实时音频可视化。它会读取旁边的任务栏颜色并在浅色与深色文字间切换，在任何壁纸上都清晰可读。在小组件上滚动即可切换媒体来源。

外设电量
通过 Bluetooth、Bluetooth LE、Google Fast Pair、DualSense、Razer、Logitech 和 Jabra，为无线鼠标、键盘、耳机和手柄显示电量环。连接、断开、充电和电量低时弹出提示。

还有
- Caps、Num、Scroll 和 Insert 锁定键弹出面板
- 切换曲目时的正在播放弹出面板
- 插拔充电器时的弹出面板
- 浅色、深色或跟随系统主题；强调色来自系统或专辑封面
- 应用过滤：用白名单或黑名单决定哪些播放器可以显示弹出面板
- 在全屏应用上自动隐藏
- 十一种语言，无需重启即可切换
- 设置备份与恢复

可选的 Pro Discord 小组件可显示语音频道和参与者，并提供可选的语音控制。

隐私
无需 MediaFlyouts 账户，无遥测和广告。可选功能可能使用网络。设置保存在本地文件中，可随时导出、导入或删除。

Media Flyouts 常驻托盘，可随 Windows 启动。通过托盘图标打开仪表板，配置每个弹出面板的位置、时长和显示器。""",
    Pro="""MEDIA FLYOUTS PRO
应用免费。专业版功能包括：音频可视化、按应用音量混音器、外设电量（小组件、弹出面板和低电量提醒）、正在播放样式、媒体小组件选项以及 Discord 语音小组件。其余功能永久免费。每次全新安装可免费试用专业版 15 天；之后通过应用内一次性购买 MediaFlyouts Pro（约 ¥18，按您所在地区货币显示）即可在同一账户的所有电脑上永久解锁。无订阅。若您在 Media Flyouts 付费时期购买过，则已拥有专业版。""",
    PrivacyHeading="隐私",
    ReleaseNotes="""- Discord 语音小组件。在“任务栏小组件”>“Discord 小组件”中连接 Discord，即可查看语音频道、参与者和发言状态。此小组件是 Pro 功能。
- 可选语音控制。在 Discord 小组件设置中启用语音控制，即可将自己静音或关闭声音、离开频道，或仅为自己静音其他参与者。
- 更清晰的浏览器名称。使用更新后的浏览器扩展，媒体小组件可以显示网站名称，而不只是浏览器名称。
- 浏览器连接设置。Store 版本现在将浏览器连接注册在应用包之外。更新后，请再次运行浏览器扩展安装。""",
    Features=[
        "带专辑封面、进度条、重复和随机播放的 Fluent 风格媒体弹出面板",
        "取代 Windows 叠加层的音量弹出面板，含按应用混音器",
        "带播放控制和全部暂停的任务栏正在播放小组件",
        "小组件背后的实时音频可视化，四种样式",
        "小组件根据任务栏和壁纸自动调整颜色",
        "Bluetooth、Fast Pair、DualSense、Razer、Logitech 和 Jabra 设备的电量环",
        "连接、断开、充电和电量低时的外设弹出面板",
        "锁定键、正在播放和充电器弹出面板",
        "浅色、深色或系统主题，强调色来自系统或专辑封面",
        "十一种语言，无需重启即可切换",
        "无账户、无遥测、无广告",
    ],
    SearchTerms=["媒体弹窗", "音量弹窗", "正在播放", "任务栏小组件", "音频可视化", "电量监视", "音量混音器"],
)

T["hi"] = dict(
    Title="Media Flyouts",
    ShortDescription="Windows के लिए Fluent शैली के मीडिया, वॉल्यूम, लॉक-की और बैटरी फ्लाईआउट, साथ में लाइव विज़ुअलाइज़र वाला टास्कबार विजेट।",
    Description="""Media Flyouts Windows के पुराने मीडिया और वॉल्यूम पॉप-अप की जगह Fluent शैली के फ्लाईआउट लाता है और आपके टास्कबार पर एक कॉम्पैक्ट नाउ-प्लेइंग विजेट जोड़ता है।

मीडिया फ्लाईआउट
एल्बम आर्ट, शीर्षक, कलाकार, प्लेबैक नियंत्रण, रिपीट और शफल, और खींचने योग्य सीकबार। कुछ चलते समय मीडिया या वॉल्यूम कुंजी दबाने पर दिखता है। कॉम्पैक्ट या केंद्रित लेआउट चुनें, या इसे स्क्रीन पर पिन करें।

वॉल्यूम फ्लाईआउट और मिक्सर
Windows के वॉल्यूम ओवरले की जगह लेता है, डिफ़ॉल्ट आउटपुट डिवाइस का अनुसरण करता है, और असली ऐप आइकन के साथ प्रति-ऐप मिक्सर में खुलता है। अलग वॉल्यूम मिक्सर विंडो ट्रे मेनू में एक क्लिक दूर है।

टास्कबार विजेट
सिस्टम ट्रे के बगल में डॉक किया गया नाउ-प्लेइंग डिस्प्ले, वैकल्पिक प्लेबैक नियंत्रण, सब रोकें / सब चलाएँ बटन, स्क्रॉल होते शीर्षक और चार शैलियों में लाइव ऑडियो विज़ुअलाइज़र के साथ। यह बगल के टास्कबार को पढ़कर हल्के और गहरे टेक्स्ट के बीच बदलता है, ताकि किसी भी वॉलपेपर पर पढ़ने योग्य रहे। मीडिया स्रोत बदलने के लिए इस पर स्क्रॉल करें।

पेरिफेरल बैटरी
Bluetooth, Bluetooth LE, Google Fast Pair, DualSense, Razer, Logitech और Jabra के ज़रिए वायरलेस माउस, कीबोर्ड, हेडसेट और कंट्रोलर के लिए बैटरी रिंग। कनेक्ट, डिस्कनेक्ट, चार्जिंग और कम बैटरी पर फ्लाईआउट।

और भी
- Caps, Num, Scroll और Insert के लिए लॉक-की फ्लाईआउट
- ट्रैक बदलने पर नाउ-प्लेइंग फ्लाईआउट
- चार्जर लगाने और हटाने पर फ्लाईआउट
- लाइट, डार्क या सिस्टम थीम; एक्सेंट सिस्टम या एल्बम आर्ट से
- ऐप फ़िल्टरिंग: कौन से प्लेयर फ्लाईआउट दिखा सकते हैं, इसकी व्हाइटलिस्ट या ब्लैकलिस्ट
- फ़ुलस्क्रीन ऐप्स पर अपने आप छिप जाता है
- ग्यारह भाषाएँ, बिना रीस्टार्ट के बदलें
- सेटिंग्स का बैकअप और पुनर्स्थापना

वैकल्पिक Pro Discord विजेट वॉइस चैनल और प्रतिभागियों को दिखाता है और वैकल्पिक वॉइस नियंत्रण देता है।

गोपनीयता
MediaFlyouts खाता, टेलीमेट्री या विज्ञापन नहीं हैं। वैकल्पिक सुविधाएँ नेटवर्क का उपयोग कर सकती हैं। सेटिंग्स एक स्थानीय फ़ाइल में रहती हैं जिसे आप निर्यात, आयात या हटा सकते हैं।

Media Flyouts ट्रे में चलता है और चाहें तो Windows के साथ शुरू होता है। हर फ्लाईआउट की स्थिति, अवधि और मॉनिटर सेट करने के लिए ट्रे आइकन से डैशबोर्ड खोलें।""",
    Pro="""MEDIA FLYOUTS PRO
ऐप मुफ़्त है। प्रो सुविधाओं में शामिल हैं: ऑडियो विज़ुअलाइज़र, प्रति-ऐप वॉल्यूम मिक्सर, पेरिफ़ेरल बैटरी (विजेट, फ्लाईआउट और कम बैटरी सूचना), नाउ प्लेइंग शैलियाँ, मीडिया विजेट विकल्प और Discord वॉइस विजेट। बाकी सब हमेशा के लिए मुफ़्त है। हर नए इंस्टॉल को 15 दिन का प्रो ट्रायल मिलता है; उसके बाद MediaFlyouts Pro की एक बार की इन-ऐप ख़रीद (₹199, आपकी मुद्रा में दिखाई जाती है) इसे आपके हर PC पर हमेशा के लिए अनलॉक कर देती है। कोई सदस्यता नहीं। यदि आपने Media Flyouts को सशुल्क ऐप रहते हुए ख़रीदा था, तो प्रो आपके पास पहले से है।""",
    PrivacyHeading="गोपनीयता",
    ReleaseNotes="""- Discord वॉइस विजेट। टास्कबार विजेट > Discord विजेट में Discord जोड़कर अपना वॉइस चैनल, प्रतिभागी और बोलने की स्थिति देखें। यह विजेट Pro सुविधा है।
- वैकल्पिक वॉइस नियंत्रण। Discord विजेट की सेटिंग में इन्हें चालू करके अपना माइक्रोफ़ोन या आवाज़ बंद करें, चैनल छोड़ें या दूसरे प्रतिभागियों को केवल अपने लिए म्यूट करें।
- ब्राउज़र के स्पष्ट नाम। अपडेट किए गए ब्राउज़र एक्सटेंशन से मीडिया विजेट केवल ब्राउज़र के बजाय वेबसाइट का नाम दिखा सकता है।
- ब्राउज़र कनेक्शन सेटअप। Store संस्करण अब ऐप पैकेज के बाहर ब्राउज़र कनेक्शन दर्ज करता है। अपडेट के बाद ब्राउज़र एक्सटेंशन की स्थापना फिर से चलाएँ।""",
    Features=[
        "एल्बम आर्ट, सीकबार, रिपीट और शफल के साथ Fluent शैली का मीडिया फ्लाईआउट",
        "Windows ओवरले की जगह लेने वाला वॉल्यूम फ्लाईआउट, प्रति-ऐप मिक्सर के साथ",
        "प्लेबैक नियंत्रण और सब रोकें के साथ टास्कबार नाउ-प्लेइंग विजेट",
        "विजेट के पीछे लाइव ऑडियो विज़ुअलाइज़र, चार शैलियाँ",
        "विजेट टास्कबार और वॉलपेपर के अनुसार रंग बदलते हैं",
        "Bluetooth, Fast Pair, DualSense, Razer, Logitech और Jabra डिवाइस के लिए बैटरी रिंग",
        "कनेक्ट, डिस्कनेक्ट, चार्जिंग और कम बैटरी पर पेरिफेरल फ्लाईआउट",
        "लॉक-की, नाउ-प्लेइंग और चार्जर फ्लाईआउट",
        "सिस्टम या एल्बम-आर्ट एक्सेंट के साथ लाइट, डार्क या सिस्टम थीम",
        "ग्यारह भाषाएँ, बिना रीस्टार्ट के बदलें",
        "कोई खाता नहीं, कोई टेलीमेट्री नहीं, कोई विज्ञापन नहीं",
    ],
    SearchTerms=["मीडिया फ्लाईआउट", "वॉल्यूम फ्लाईआउट", "नाउ प्लेइंग", "टास्कबार विजेट", "ऑडियो विज़ुअलाइज़र", "बैटरी मॉनिटर", "वॉल्यूम मिक्सर"],
)

T["ar"] = dict(
    Title="Media Flyouts",
    ShortDescription="نوافذ منبثقة بنمط Fluent للوسائط والصوت ومفاتيح القفل والبطارية في Windows، مع أداة شريط مهام تعرض ما يتم تشغيله ومصوّر صوتي مباشر.",
    Description="""يستبدل Media Flyouts نوافذ الوسائط والصوت القديمة في Windows بنوافذ منبثقة بنمط Fluent، ويضيف أداة مدمجة لعرض ما يتم تشغيله إلى شريط المهام.

نافذة الوسائط
صورة الألبوم والعنوان والفنان وأزرار التحكم والتكرار والخلط وشريط تقدم قابل للسحب. تظهر عند الضغط على مفاتيح الوسائط أو الصوت أثناء التشغيل. اختر تخطيطًا مدمجًا أو متوسطًا، أو ثبّتها على الشاشة.

نافذة الصوت وخلاط الصوت
تحل محل طبقة الصوت الأصلية، وتتبع جهاز الإخراج الافتراضي، وتتوسع إلى خلاط لكل تطبيق مع أيقونات التطبيقات الحقيقية. نافذة خلاط صوت مستقلة على بُعد نقرة واحدة من قائمة علبة النظام.

أداة شريط المهام
عرض لما يتم تشغيله بجوار منطقة الإعلام، مع أزرار تحكم اختيارية، وزر إيقاف الكل مؤقتًا / تشغيل الكل، وعناوين متحركة، ومصوّر صوتي مباشر بأربعة أنماط. تقرأ الأداة شريط المهام المجاور وتبدّل بين النص الفاتح والداكن لتبقى مقروءة فوق أي خلفية. مرّر فوقها للتبديل بين مصادر الوسائط.

بطارية الأجهزة الطرفية
حلقات بطارية للفأرة ولوحة المفاتيح وسماعات الرأس وأذرع التحكم اللاسلكية عبر Bluetooth وBluetooth LE وGoogle Fast Pair وDualSense وRazer وLogitech وJabra. نوافذ منبثقة عند الاتصال والانفصال والشحن وانخفاض البطارية.

وأيضًا
- نافذة لمفاتيح Caps وNum وScroll وInsert
- نافذة «قيد التشغيل» عند تغيّر المقطع
- نافذة للشاحن عند التوصيل والفصل
- سمة فاتحة أو داكنة أو حسب النظام؛ لون التمييز من النظام أو من صورة الألبوم
- تصفية التطبيقات: قائمة سماح أو حظر للمشغّلات التي يمكنها إظهار النوافذ
- إخفاء تلقائي فوق تطبيقات ملء الشاشة
- إحدى عشرة لغة، تبديل دون إعادة تشغيل
- نسخ احتياطي للإعدادات واستعادتها

تعرض أداة Discord Pro الاختيارية قناتك الصوتية والمشاركين، مع عناصر تحكم صوتية اختيارية.

الخصوصية
لا حساب MediaFlyouts ولا قياس عن بُعد ولا إعلانات. قد تستخدم الميزات الاختيارية الشبكة. تبقى الإعدادات في ملف محلي يمكنك تصديره أو استيراده أو حذفه.

يعمل Media Flyouts في علبة النظام ويبدأ مع Windows إن أردت. افتح لوحة التحكم من أيقونة علبة النظام لضبط موضع كل نافذة ومدتها وشاشتها.""",
    Pro="""MEDIA FLYOUTS PRO
التطبيق مجاني. تشمل ميزات برو: مصوّر الصوت، وخلاط الصوت لكل تطبيق، وبطارية الأجهزة الطرفية (الأداة والنافذة وتنبيه انخفاض البطارية)، وأنماط «قيد التشغيل»، وخيارات أداة الوسائط، وأداة Discord الصوتية. كل ما عدا ذلك مجاني للأبد. كل تثبيت جديد يحصل على تجربة برو لمدة 15 يومًا؛ بعدها يفتح شراء MediaFlyouts Pro لمرة واحدة داخل التطبيق (نحو 9,99 ر.س، يُعرض بعملتك) كل شيء للأبد على جميع أجهزتك. بلا اشتراك. إذا اشتريت Media Flyouts عندما كان تطبيقًا مدفوعًا فأنت تملك برو بالفعل.""",
    PrivacyHeading="الخصوصية",
    ReleaseNotes="""- أداة Discord الصوتية. من أداة شريط المهام > أداة Discord، اربط Discord لرؤية قناتك الصوتية والمشاركين وحالة التحدث. هذه الأداة من ميزات Pro.
- عناصر تحكم صوتية اختيارية. فعّلها في إعدادات أداة Discord لكتم الميكروفون أو الصوت، أو مغادرة القناة، أو كتم مشاركين آخرين لديك فقط.
- أسماء متصفحات أوضح. مع إضافة المتصفح المحدّثة، يمكن لأداة الوسائط عرض اسم الموقع بدلًا من اسم المتصفح فقط.
- إعداد اتصال المتصفح. يسجّل إصدار Store اتصال المتصفح الآن خارج حزمة التطبيق. بعد التحديث، شغّل تثبيت إضافة المتصفح مرة أخرى.""",
    Features=[
        "نافذة وسائط بنمط Fluent مع صورة الألبوم وشريط التقدم والتكرار والخلط",
        "نافذة صوت تحل محل طبقة Windows، مع خلاط لكل تطبيق",
        "أداة شريط مهام لما يتم تشغيله مع أزرار تحكم وإيقاف الكل مؤقتًا",
        "مصوّر صوتي مباشر خلف الأداة بأربعة أنماط",
        "تكيّف الأدوات ألوانها مع شريط المهام والخلفية",
        "حلقات بطارية لأجهزة Bluetooth وFast Pair وDualSense وRazer وLogitech وJabra",
        "نوافذ للأجهزة الطرفية عند الاتصال والانفصال والشحن وانخفاض البطارية",
        "نوافذ لمفاتيح القفل و«قيد التشغيل» والشاحن",
        "سمة فاتحة أو داكنة أو حسب النظام مع لون تمييز من النظام أو صورة الألبوم",
        "إحدى عشرة لغة، تبديل دون إعادة تشغيل",
        "لا حساب ولا قياس عن بُعد ولا إعلانات",
    ],
    SearchTerms=["نافذة وسائط", "نافذة صوت", "قيد التشغيل", "أداة شريط المهام", "مصوّر صوتي", "مراقب البطارية", "خلاط الصوت"],
)

# Shared, language-independent values.
DEV_STUDIO = "ScleaverZer0ne"
COPYRIGHT = "© 2026 ScleaverZer0ne. All rights reserved."

# --------------------------------------------------------------- generate ---

def value_for(field: str, lang: str) -> str | None:
    t = T[lang]
    if field == "Description":
        # The Pro section sits before the privacy section (Store policy 10.8.4).
        anchor = "\n" + t["PrivacyHeading"] + "\n"
        assert anchor in t["Description"], lang
        return t["Description"].replace(anchor, "\n" + t["Pro"] + "\n" + anchor, 1)
    if field in ("Title", "ShortDescription", "ReleaseNotes"):
        return t[field]
    if field == "DevStudio":
        return DEV_STUDIO
    if field == "CopyrightTrademarkInformation":
        return COPYRIGHT
    caption = re.fullmatch(r"DesktopScreenshotCaption(\d+)", field)
    if caption:
        return caption_for(int(caption.group(1)) - 1, lang)
    for prefix, key in (("Feature", "Features"), ("SearchTerm", "SearchTerms")):
        if field.startswith(prefix) and field[len(prefix):].isdigit():
            idx = int(field[len(prefix):]) - 1
            items = t[key]
            return items[idx] if idx < len(items) else ""
    return None  # not a text field we manage


with SRC.open(encoding="utf-8-sig", newline="") as f:
    rows = list(csv.reader(f))

header = rows[0]
col = {name: i for i, name in enumerate(header)}
missing = [l for l in LANGS if l not in col]
if missing:
    sys.exit(f"export lacks language columns: {missing}")

if ARGS.trailers_only:
    folder = OUT_ROOT / "trailers"
    # Unlike empty screenshot cells, omitted trailer rows can remove existing assets.
    trailer_rows = [row for row in rows[1:] if row and row[col["Field"]].startswith("Trailer")]
    slots = {row[col["Field"]]: row for row in trailer_rows}
    for field in ("Trailer1", "TrailerThumbnail1", "TrailerTitle1"):
        if field not in slots:
            sys.exit(f"export lacks {field}; export the current app listing from Partner Center")
        slots[field].extend([""] * (len(header) - len(slots[field])))
    for lang in LANGS:
        for field, suffix in (("Trailer1", ".mp4"), ("TrailerThumbnail1", ".png")):
            asset = folder / f"flow-{lang}{suffix}"
            if not asset.is_file() or not asset.stat().st_size:
                sys.exit(f"missing trailer asset: {asset}; no CSV written")
            slots[field][col[lang]] = f"{folder.name}/{asset.name}"
        slots["TrailerTitle1"][col[lang]] = f"MediaFlyouts — {TRAILER_TITLES[lang]}"
    with (folder / "listing-import.csv").open("w", encoding="utf-8-sig", newline="") as output:
        csv.writer(output).writerows([header, *trailer_rows])
    print(f"wrote {folder.name}/listing-import.csv with {len(LANGS)} localized trailers")
    sys.exit(0)

# Partner Center limits. Checked before anything is written.
LIMITS = {"Title": 256, "ShortDescription": 1000, "Description": 10000, "ReleaseNotes": 1500,
          "Feature": 200, "DesktopScreenshotCaption": 200, "SearchTerm": 30}
problems = []
if len(SCREENSHOTS) > 10:
    problems.append(f"{len(SCREENSHOTS)} screenshots: the Store shows at most 10")
for lang in LANGS:
    t = T[lang]
    for k in ("Title", "ShortDescription", "Description", "ReleaseNotes"):
        n = len(value_for(k, lang))
        if n > LIMITS[k]:
            problems.append(f"{lang} {k}: {n} > {LIMITS[k]}")
    for k, lim in (("Features", LIMITS["Feature"]), ("SearchTerms", LIMITS["SearchTerm"])):
        for i, s in enumerate(t[k], 1):
            if len(s) > lim:
                problems.append(f"{lang} {k}[{i}]: {len(s)} > {lim}: {s[:40]}")
    for i in range(len(SCREENSHOTS)):
        try:
            s = caption_for(i, lang)
        except KeyError as missing_key:
            problems.append(f"{lang} caption {i + 1}: no entry {missing_key}")
            continue
        if not s or len(s) > LIMITS["DesktopScreenshotCaption"]:
            problems.append(f"{lang} caption {i + 1}: {len(s)} characters: {s[:40]}")
    if len(t["Features"]) > 20 or len(t["SearchTerms"]) > 7:
        problems.append(f"{lang}: count mismatch")
if problems:
    sys.exit("limits exceeded, nothing written:\n  " + "\n  ".join(problems))

trailer_assets = {}
if ARGS.include_trailer:
    present = {row[col["Field"]] for row in rows[1:] if len(row) > col["Field"]}
    required = {"Trailer1", "TrailerThumbnail1", "TrailerTitle1"}
    if required - present:
        sys.exit(f"export lacks required fields: {', '.join(sorted(required - present))}")
    for row in rows[1:]:
        if not row or not row[col["Field"]].startswith("Trailer"):
            continue
        field = row[col["Field"]]
        if row[col["Type (Type)"]] == "Text":
            continue
        for column in ["default", *SELECTED_LANGS]:
            value = row[col[column]] if col[column] < len(row) else ""
            if column != "default" and field in ("Trailer1", "TrailerThumbnail1"):
                continue
            if value and not value.startswith(("https://", "http://")):
                sys.exit(f"{field} for {column} contains a local path; use a Partner Center export")
    for lang in SELECTED_LANGS:
        trailer_assets[lang] = []
        for suffix in (".mp4", ".png"):
            asset = OUT_ROOT / "trailers" / f"flow-{lang}{suffix}"
            if not asset.is_file() or not asset.stat().st_size:
                sys.exit(f"missing trailer asset: {asset}; nothing written")
            trailer_assets[lang].append(asset)

if ARGS.all_in_one:
    folder = OUT_ROOT / "all-listings"
    assets = {}
    required = {f"DesktopScreenshot{i}" for i in range(1, len(SCREENSHOTS) + 1)}
    required.update(("Trailer1", "TrailerThumbnail1", "TrailerTitle1"))
    present = {row[col["Field"]] for row in rows[1:] if len(row) > col["Field"]}
    if required - present:
        sys.exit(f"export lacks required fields: {', '.join(sorted(required - present))}")
    output_rows = [rows[0][:]]
    for source_row in rows[1:]:
        row = source_row[:] + [""] * max(0, len(header) - len(source_row))
        field, ftype = row[col["Field"]], row[col["Type (Type)"]]
        slot = re.fullmatch(r"DesktopScreenshot(\d+)", field)
        if slot and int(slot.group(1)) - 1 < len(SCREENSHOTS):
            index = int(slot.group(1)) - 1
            for lang in LANGS:
                shot = SHOTS / SCREENSHOTS[index].format(lang=SHOT_LANG[lang])
                name = import_name(shot)
                assets[name] = shot
                row[col[lang]] = f"{folder.name}/{name}"
        elif slot and int(slot.group(1)) - 1 == DASHBOARD_SCREENSHOT_INDEX:
            for lang in LANGS:
                row[col[lang]] = ""
        elif field in ("Trailer1", "TrailerThumbnail1"):
            suffix = ".mp4" if field == "Trailer1" else ".png"
            for lang in LANGS:
                name = f"flow-{lang}{suffix}"
                assets[name] = OUT_ROOT / "trailers" / name
                row[col[lang]] = f"{folder.name}/{name}"
        elif field == "TrailerTitle1":
            for lang in LANGS:
                row[col[lang]] = f"MediaFlyouts — {TRAILER_TITLES[lang]}"
        elif ftype == "Text":
            for lang in LANGS:
                value = value_for(field, lang)
                if value is not None:
                    row[col[lang]] = value
        output_rows.append(row)
    missing_assets = [path for path in assets.values() if not path.is_file() or not path.stat().st_size]
    if missing_assets:
        sys.exit("missing assets, nothing written:\n  " + "\n  ".join(map(str, missing_assets)))
    folder.mkdir(parents=True, exist_ok=True)
    for name, source in assets.items():
        shutil.copy2(source, folder / name)
    with (folder / "listing-import.csv").open("w", encoding="utf-8-sig", newline="") as output:
        csv.writer(output, lineterminator="\r\n").writerows(output_rows)
    print(f"wrote {folder}/listing-import.csv with {len(LANGS)} listings and {len(assets)} assets")
    sys.exit(0)

packages = []
shots_missing = set()
for lang in SELECTED_LANGS:
    package_rows = [rows[0][:]] + [row[:] for row in rows[1:]]
    changed = 0
    shots_used = set()
    for row in package_rows[1:]:
        if len(row) < len(header):
            row.extend([""] * (len(header) - len(row)))
        field, ftype = row[col["Field"]], row[col["Type (Type)"]]
        if ARGS.include_trailer and field in ("Trailer1", "TrailerThumbnail1", "TrailerTitle1"):
            if field == "TrailerTitle1":
                row[col[lang]] = f"MediaFlyouts — {TRAILER_TITLES[lang]}"
            else:
                suffix = ".mp4" if field == "Trailer1" else ".png"
                row[col[lang]] = f"{lang}/flow-{lang}{suffix}"
            changed += 1
            continue
        slot = re.fullmatch(r"DesktopScreenshot(\d+)", field)
        if slot:
            for image_lang in LANGS:
                if image_lang != lang:
                    # Empty image cells keep other languages out of this import.
                    row[col[image_lang]] = ""
            index = int(slot.group(1)) - 1
            if index == DASHBOARD_SCREENSHOT_INDEX:
                for image_lang in LANGS:
                    row[col[image_lang]] = ""
                continue
            if index >= len(SCREENSHOTS):
                continue
            # A URL is an image already on Partner Center. It stays unless replacing.
            if row[col[lang]].startswith("http") and not REPLACE_SHOTS:
                continue
            shot = SHOTS / SCREENSHOTS[index].format(lang=SHOT_LANG[lang])
            if not shot.exists():
                shots_missing.add((lang, shot))
                continue
            row[col[lang]] = f"{lang}/{import_name(shot)}"
            shots_used.add(shot)
            changed += 1
            continue
        if ftype != "Text":
            continue
        if ARGS.screenshots_only and not field.startswith("DesktopScreenshotCaption"):
            continue
        for text_lang in LANGS:
            value = value_for(field, text_lang)
            if value is not None and row[col[text_lang]] != value:
                row[col[text_lang]] = value
                changed += 1

    if len({import_name(shot) for shot in shots_used}) != len(shots_used):
        sys.exit(f"two screenshots map to one file name in the {lang} import folder")
    packages.append((lang, package_rows, changed, shots_used))

if shots_missing:
    names = "\n  ".join(f"{lang}: {shot.relative_to(HERE)}" for lang, shot in sorted(shots_missing))
    sys.exit(f"screenshot files missing, nothing written:\n  {names}\n"
             "Run tools\\store\\scripts\\make-screenshots.ps1 first.")

OUT_ROOT.mkdir(exist_ok=True)
legacy_csv = OUT_ROOT / "listing-import.csv"
if legacy_csv.exists():
    legacy_csv.unlink()
for old in OUT_ROOT.glob("*.png"):
    old.unlink()
for lang, package_rows, changed, shots_used in packages:
    out_dir = OUT_ROOT / lang
    out_dir.mkdir(exist_ok=True)
    for old in out_dir.glob("*.png"):
        old.unlink()
    for shot in sorted(shots_used):
        shutil.copy2(shot, out_dir / import_name(shot))
    for asset in trailer_assets.get(lang, []):
        shutil.copy2(asset, out_dir / asset.name)
    with (out_dir / "listing-import.csv").open("w", encoding="utf-8-sig", newline="") as f:
        w = csv.writer(f, lineterminator="\r\n", quoting=csv.QUOTE_MINIMAL)
        if ARGS.include_trailer:
            columns = [i for i, name in enumerate(header) if name not in LANGS or name == lang]
            w.writerows([[row[i] for i in columns] for row in package_rows])
        else:
            w.writerows(package_rows)

if ARGS.screenshots_only:
    mode = "screenshots and captions only"
elif REPLACE_SHOTS:
    mode = "text, and every selected-language screenshot slot"
else:
    mode = "text, and selected-language screenshots for empty slots"
for lang, package_rows, changed, shots_used in packages:
    print(f"wrote {OUT_ROOT.name}/{lang}/listing-import.csv "
          f"({len(package_rows) - 1} rows, {changed} cells updated; {mode}) "
          f"+ {len(shots_used)} screenshots")
print("limits: OK")
