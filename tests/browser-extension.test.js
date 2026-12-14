"use strict";

const assert = require("node:assert/strict");
const crypto = require("node:crypto");
const fs = require("node:fs");
const path = require("node:path");
const test = require("node:test");
const vm = require("node:vm");

const source = fs.readFileSync(path.join(__dirname, "../browser-extension/background.js"), "utf8");

function createHarness(tabs, userAgent = "Chrome/120", brave = undefined) {
    const messages = [];
    const scriptCalls = [];
    const tabMessages = [];
    const listener = { addListener() {} };
    let onNativeMessage = null;
    let onRuntimeMessage = null;
    const harness = { frameAnswers: true };
    tabs.forEach((tab, index) => {
        if(tab.id === undefined)
            tab.id = index + 1;
        if(tab.audible === undefined)
            tab.audible = true;
    });
    const context = {
        navigator: { userAgent, brave },
        URL,
        console,
        AbortSignal,
        btoa: value => Buffer.from(value, "binary").toString("base64"),
        fetch: async () => ({ ok: true, body: new Blob(["icon"]).stream() }),
        Blob,
        createImageBitmap: async () => ({ width: 1024, height: 512, close() {} }),
        OffscreenCanvas: class {
            constructor(width, height) {
                this.width = width;
                this.height = height;
            }
            getContext() {
                return { drawImage() {} };
            }
            async convertToBlob() {
                return new Blob([`${this.width}x${this.height}`]);
            }
        },
        chrome: {
            tabs: {
                sendMessage: async (tabId, message, options) => {
                    tabMessages.push({ tabId, message, options });
                    if(!harness.frameAnswers)
                        throw new Error("Receiving end does not exist");
                    return true;
                },
                query: async query => query.audible ? tabs.filter(tab => tab.audible) : tabs.filter(tab => tab.active),
                get: async id => {
                    const tab = tabs.find(candidate => candidate.id === id);
                    if(!tab)
                        throw new Error("Tab closed");
                    return tab;
                },
                onUpdated: listener, onRemoved: listener, onCreated: listener, onActivated: listener
            },
            scripting: {
                executeScript: async details => {
                    scriptCalls.push(details);
                }
            },
            alarms: { onAlarm: listener, create() {} },
            runtime: {
                onMessage: { addListener: callback => { onRuntimeMessage = callback; } },
                connectNative: () => ({
                    onDisconnect: listener,
                    onMessage: { addListener: callback => { onNativeMessage = callback; } },
                    postMessage: value => messages.push(value)
                })
            }
        }
    };
    vm.createContext(context);
    vm.runInContext(source, context);
    return Object.assign(harness, {
        context,
        messages,
        scriptCalls,
        tabMessages,
        sendNativeMessage: message => onNativeMessage && onNativeMessage(message),
        // A content script report. Resolves after the resulting app message is posted.
        report: async (state, tab, frameId = 0) => {
            const before = messages.length;
            onRuntimeMessage({ type: "mediaflyouts-media", ...state }, { tab, frameId });
            for(let turn = 0; turn < 50 && messages.length === before; ++turn)
                await new Promise(resolve => setImmediate(resolve));
            return messages.at(-1);
        }
    });
}

test("sends the one audible tab and its icon", async () => {
    const harness = createHarness([{ title: "Song", url: "https://www.music.youtube.com/watch?v=1",
                                    favIconUrl: "https://example.com/icon.png" }]);
    await vm.runInContext("updateArtwork()", harness.context);
    assert.equal(harness.messages.at(-1).title, "Song");
    assert.equal(harness.messages.at(-1).siteHost, "music.youtube.com");
    assert.equal(harness.messages.at(-1).icon, "aWNvbg==");
    assert.equal(harness.messages.at(-1).browser, "chrome");
});

test("does not choose between multiple audible tabs", async () => {
    const harness = createHarness([{ title: "One" }, { title: "Two" }], "Firefox/130");
    await vm.runInContext("updateArtwork()", harness.context);
    assert.equal(harness.messages.at(-1).audibleCount, 2);
    assert.equal(harness.messages.at(-1).icon, "");
    assert.equal(harness.messages.at(-1).browser, "firefox");
});

test("does not fetch unsupported icon URLs", async () => {
    const harness = createHarness([{ title: "Song", favIconUrl: "file:///private" }], "Chrome/120 Edg/120");
    await vm.runInContext("updateArtwork()", harness.context);
    assert.equal(harness.messages.at(-1).icon, "");
    assert.equal(harness.messages.at(-1).browser, "msedge");
});

test("limits downloaded icon data", async () => {
    const harness = createHarness([{ title: "Song", favIconUrl: "https://example.com/icon.png" }]);
    harness.context.fetch = async () => ({ ok: true, body: new Blob([Buffer.alloc(90 * 1024)]).stream() });
    await vm.runInContext("updateArtwork()", harness.context);
    assert.equal(harness.messages.at(-1).icon, "");
});

test("development manifest key matches the registered extension ID", () => {
    const manifest = JSON.parse(fs.readFileSync(path.join(__dirname, "../browser-extension/manifest.chromium.json")));
    const digest = crypto.createHash("sha256").update(Buffer.from(manifest.key, "base64")).digest().subarray(0, 16);
    const id = [...digest].flatMap(byte => [byte >> 4, byte & 15]).map(value => String.fromCharCode(97 + value)).join("");
    assert.equal(id, "pmblljpkoajpojjjeidepiddahgpilge");
});

test("both browser manifests grant the scripting permission", () => {
    for(const browser of ["chromium", "firefox"]) {
        const manifest = JSON.parse(fs.readFileSync(path.join(__dirname, `../browser-extension/manifest.${browser}.json`)));
        assert.ok(manifest.permissions.includes("scripting"));
        assert.equal(manifest.version, "1.2.0");
    }
});

test("both browser manifests include generated app icons", () => {
    const extensionDir = path.join(__dirname, "../browser-extension");
    const expectedSizes = {
        chromium: ["16", "32", "48", "128"],
        firefox: ["48", "96"]
    };

    for(const [browser, sizes] of Object.entries(expectedSizes)) {
        const manifest = JSON.parse(fs.readFileSync(path.join(extensionDir, `manifest.${browser}.json`)));
        for(const size of sizes) {
            const iconPath = path.join(extensionDir, manifest.icons[size]);
            assert.ok(fs.existsSync(iconPath), `${browser} ${size}px icon is missing`);
            const icon = fs.readFileSync(iconPath);
            assert.equal(icon.toString("ascii", 1, 4), "PNG");
            assert.equal(icon.readUInt32BE(16), Number(size));
            assert.equal(icon.readUInt32BE(20), Number(size));
        }
    }
});

test("identifies Brave independently from Chrome", async () => {
    const harness = createHarness([{ title: "Song" }], "Chrome/120", { isBrave: async () => true });
    await vm.runInContext("updateArtwork()", harness.context);
    assert.equal(harness.messages.at(-1).browser, "brave");
});

test("keeps the last audible tab after playback pauses", async () => {
    const tabs = [{ title: "Song", favIconUrl: "https://example.com/icon.png" }];
    const harness = createHarness(tabs);
    await vm.runInContext("updateArtwork()", harness.context);
    tabs[0].audible = false;
    await vm.runInContext("updateArtwork()", harness.context);
    assert.equal(harness.messages.at(-1).audibleCount, 0);
    assert.equal(harness.messages.at(-1).title, "Song");
    assert.equal(harness.messages.at(-1).icon, "aWNvbg==");
    tabs.pop();
    await vm.runInContext("updateArtwork()", harness.context);
    assert.equal(harness.messages.at(-1).icon, "");
});

test("uses the active tab when no audible tab has been identified", async () => {
    const harness = createHarness([{ title: "Video", active: true, audible: false,
                                     favIconUrl: "https://example.com/icon.png" }]);
    await vm.runInContext("updateArtwork()", harness.context);
    assert.equal(harness.messages.at(-1).audibleCount, 0);
    assert.equal(harness.messages.at(-1).title, "Video");
    assert.equal(harness.messages.at(-1).icon, "aWNvbg==");
});

test("pauses media in all audible tabs concurrently", async () => {
    const harness = createHarness([
        { title: "First", audible: true },
        { title: "Silent", audible: false },
        { title: "Second", audible: true }
    ]);

    await vm.runInContext("updateArtwork()", harness.context);
    harness.sendNativeMessage({ command: "pauseAudibleTabs" });
    await new Promise(resolve => setImmediate(resolve));

    assert.deepEqual(harness.scriptCalls.map(call => call.target.tabId), [1, 3]);
    assert.ok(harness.scriptCalls.every(call => call.target.allFrames));
    assert.ok(harness.scriptCalls.every(call => call.func.toString().includes("media.pause()")));
});

const mutedSong = { playing: true, muted: true, title: "Song", artist: "Artist", album: "Album", position: 12,
                    duration: 200, rate: 1, actions: "nexttrack", artwork: "https://example.com/cover.jpg" };

test("reports muted playback with scaled cover art until it becomes audible", async () => {
    const tabs = [{ title: "Tab title" }];
    const harness = createHarness(tabs);
    const message = await harness.report(mutedSong, tabs[0], 3);
    assert.equal(message.media.title, "Song");
    assert.equal(message.media.artist, "Artist");
    assert.equal(message.media.playing, true);
    assert.equal(message.media.position, 12);
    assert.equal(message.media.canNext, true);
    assert.equal(message.media.canPrevious, false);
    // 1024x512 source scaled to fit 256.
    assert.equal(Buffer.from(message.media.art, "base64").toString(), "256x128");
    assert.equal(message.audibleCount, 1);

    const audible = await harness.report({ ...mutedSong, muted: false }, tabs[0], 3);
    assert.equal(audible.media, undefined);
});

test("treats playback in a muted tab as silent and falls back to the tab title", async () => {
    const tabs = [{ title: "Tab title", mutedInfo: { muted: true } }];
    const harness = createHarness(tabs);
    const message = await harness.report({ ...mutedSong, muted: false, title: "" }, tabs[0]);
    assert.equal(message.media.title, "Tab title");
});

test("keeps the paused muted source and ignores other frames", async () => {
    const tabs = [{ title: "Music" }, { title: "Other" }];
    const harness = createHarness(tabs);
    await harness.report(mutedSong, tabs[0]);
    const paused = await harness.report({ ...mutedSong, playing: false }, tabs[0]);
    assert.equal(paused.media.playing, false);

    // Another frame: audible playback, a pause, and a page unload do not replace or clear it.
    for(const state of [{ ...mutedSong, muted: false, title: "Loud" }, { ...mutedSong, playing: false, title: "Idle" },
                        { gone: true }]) {
        harness.context.updateArtwork();
        const message = await harness.report(state, tabs[1]);
        assert.equal(message.media.title, "Song");
    }

    const gone = await harness.report({ gone: true }, tabs[0]);
    assert.equal(gone.media, undefined);
});

test("sends media commands to the frame that reported the muted playback", async () => {
    const tabs = [{ title: "Music" }];
    const harness = createHarness(tabs);
    harness.sendNativeMessage({ command: "media", action: "pause" });
    await new Promise(resolve => setImmediate(resolve));
    assert.equal(harness.tabMessages.length, 0);

    await harness.report(mutedSong, tabs[0], 7);
    harness.sendNativeMessage({ command: "media", action: "seek", position: 42.5 });
    harness.sendNativeMessage({ command: "media", action: "reload" });
    await new Promise(resolve => setImmediate(resolve));
    assert.deepEqual(JSON.parse(JSON.stringify(harness.tabMessages)), [{
        tabId: 1,
        message: { type: "mediaflyouts-command", action: "seek", position: 42.5 },
        options: { frameId: 7 }
    }]);
});

test("drops the muted source when its frame stops answering", async () => {
    const tabs = [{ title: "Music" }];
    const harness = createHarness(tabs);
    await harness.report(mutedSong, tabs[0]);
    await vm.runInContext("checkSilentMedia()", harness.context);
    assert.notEqual(vm.runInContext("silentMedia", harness.context), null);

    harness.frameAnswers = false;
    await vm.runInContext("checkSilentMedia()", harness.context);
    assert.equal(vm.runInContext("silentMedia", harness.context), null);
});

test("leaves out cover art that would exceed the message limit of older app versions", async () => {
    const tabs = [{ title: "Music", favIconUrl: "https://example.com/icon.png" }];
    const harness = createHarness(tabs);
    harness.context.fetch = async () => ({ ok: true, body: new Blob([Buffer.alloc(70 * 1024)]).stream() });
    harness.context.OffscreenCanvas.prototype.convertToBlob = async () => new Blob([Buffer.alloc(30 * 1024)]);
    const message = await harness.report(mutedSong, tabs[0]);
    assert.ok(message.icon.length > 90000);
    assert.equal(message.media.art, "");
    assert.ok(JSON.stringify(message).length < 128 * 1024);
});

// Loads the page-world hooks and the content script into one fake document.
function createPage() {
    const sent = [];
    const intervals = [];
    let onMessage = null;
    class HTMLMediaElement {
        constructor() {
            Object.assign(this, { paused: true, ended: false, muted: false, volume: 1, currentTime: 0, duration: 180,
                                  playbackRate: 1 });
        }
        play() {
            this.paused = false;
            return Promise.resolve();
        }
        pause() {
            this.paused = true;
        }
    }
    let metadata = null;
    const sessionPrototype = {
        get metadata() {
            return metadata;
        },
        set metadata(value) {
            metadata = value;
        }
    };
    const mediaSession = Object.create(sessionPrototype);
    mediaSession.setActionHandler = () => {};
    const document = new EventTarget();
    const context = {
        document,
        window: new EventTarget(),
        navigator: { mediaSession },
        HTMLMediaElement,
        CustomEvent,
        console,
        setTimeout,
        setInterval: () => intervals.push(true),
        clearInterval: () => intervals.pop(),
        chrome: {
            runtime: {
                sendMessage: message => {
                    sent.push(message);
                    return Promise.resolve();
                },
                onMessage: { addListener: callback => { onMessage = callback; } }
            }
        }
    };
    vm.createContext(context);
    for(const file of ["media-hooks.js", "media-probe.js"])
        vm.runInContext(fs.readFileSync(path.join(__dirname, "../browser-extension", file), "utf8"), context);
    return {
        sent,
        intervals,
        mediaSession,
        createMedia: () => new HTMLMediaElement(),
        // Media events do not bubble. The content script listens in the capture phase.
        fire: async (type, target) => {
            const event = new Event(type);
            Object.defineProperty(event, "target", { value: target });
            document.dispatchEvent(event);
            await new Promise(resolve => setTimeout(resolve, 80));
        },
        command: message => {
            let answer;
            onMessage(message, {}, value => { answer = value; });
            return answer;
        }
    };
}

test("the content script reports the playing element with the page's media session data", async () => {
    const page = createPage();
    const idle = page.createMedia();
    await page.fire("volumechange", idle);
    assert.equal(page.sent.length, 0);

    page.mediaSession.setActionHandler("nexttrack", () => {});
    page.mediaSession.metadata = { title: "Song", artist: "Artist", album: "Album", artwork: [
        { src: "https://example.com/60.jpg", sizes: "60x60" },
        { src: "https://example.com/544.jpg", sizes: "544x544" },
        { src: "https://example.com/226.jpg", sizes: "226x226" }
    ] };
    const media = page.createMedia();
    media.paused = false;
    media.muted = true;
    media.currentTime = 33;
    await page.fire("playing", media);
    assert.equal(page.sent.length, 1);
    assert.deepEqual({ ...page.sent[0] }, {
        type: "mediaflyouts-media", playing: true, muted: true, title: "Song", artist: "Artist", album: "Album",
        artwork: "https://example.com/226.jpg", position: 33, duration: 180, rate: 1, actions: "nexttrack"
    });
    assert.equal(page.intervals.length, 1);

    // Nothing changed: no second report.
    await page.fire("volumechange", media);
    assert.equal(page.sent.length, 1);

    // A track change sets new metadata without any media event.
    page.mediaSession.metadata = { title: "Next song", artist: "Artist" };
    await new Promise(resolve => setTimeout(resolve, 80));
    assert.equal(page.sent.at(-1).title, "Next song");

    media.muted = false;
    await page.fire("volumechange", media);
    assert.equal(page.sent.at(-1).muted, false);
    assert.equal(page.intervals.length, 0);
});

test("the content script runs media commands on the element and the page's handlers", async () => {
    const page = createPage();
    const calls = [];
    page.mediaSession.setActionHandler("nexttrack", details => calls.push(details.action));
    page.mediaSession.setActionHandler("previoustrack", details => calls.push(details.action));
    page.mediaSession.setActionHandler("previoustrack", null);

    assert.equal(page.command({ type: "mediaflyouts-report" }), undefined);
    const media = page.createMedia();
    media.paused = false;
    media.volume = 0;
    await page.fire("play", media);
    assert.equal(page.sent.at(-1).muted, true);
    assert.equal(page.sent.at(-1).actions, "nexttrack");

    assert.equal(page.command({ type: "mediaflyouts-report" }), true);
    page.command({ type: "mediaflyouts-command", action: "pause" });
    assert.equal(media.paused, true);
    page.command({ type: "mediaflyouts-command", action: "play" });
    assert.equal(media.paused, false);
    page.command({ type: "mediaflyouts-command", action: "seek", position: 75 });
    assert.equal(media.currentTime, 75);
    page.command({ type: "mediaflyouts-command", action: "next" });
    page.command({ type: "mediaflyouts-command", action: "previous" });
    assert.deepEqual(calls, ["nexttrack"]);
});

test("both browser manifests load the page hooks in the page world and the probe in every frame", () => {
    for(const browser of ["chromium", "firefox"]) {
        const manifest = JSON.parse(fs.readFileSync(path.join(__dirname, `../browser-extension/manifest.${browser}.json`)));
        const [hooks, probe] = manifest.content_scripts;
        assert.deepEqual(hooks.js, ["media-hooks.js"]);
        assert.equal(hooks.world, "MAIN");
        assert.deepEqual(probe.js, ["media-probe.js"]);
        assert.equal(probe.world, undefined);
        for(const script of [hooks, probe]) {
            assert.equal(script.all_frames, true);
            assert.equal(script.run_at, "document_start");
            assert.deepEqual(script.matches, manifest.host_permissions);
            for(const file of script.js)
                assert.ok(fs.existsSync(path.join(__dirname, "../browser-extension", file)));
        }
    }
});