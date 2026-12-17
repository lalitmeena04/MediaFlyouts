import QtQuick
import MediaFlyouts

QtObject {
    id: stack
    property var mediaWidget: null
    property var peripheralsWidget: null
    property var discordWidget: null

    readonly property bool enabled: pro.taskbarWidgetLayout === 1
    readonly property bool separatePeripheralPages: pro.peripheralsWidgetSeparatePages

    readonly property string mediaPage: "media"
    readonly property string discordPage: "discord"
    readonly property string peripheralsPage: "peripherals"

    onSeparatePeripheralPagesChanged: {
        log.debug("WidgetStack.separatePeripheralPages=" + separatePeripheralPages)
        if(!peripheralsWidget)
            return
        var sections = peripheralsWidget.deviceSections
        if(wanted === peripheralsPage || sections.some(function(section) { return section.label === wanted }))
            wanted = separatePeripheralPages ? (sections.length > 0 ? sections[0].label : "") : peripheralsPage
    }

    readonly property var pages: {
        var list = []
        if(!stack.enabled)
            return list
        if(stack.mediaWidget && stack.mediaWidget.eligible)
            list.push(stack.mediaPage)
        if(stack.discordWidget && stack.discordWidget.eligible)
            list.push(stack.discordPage)
        if(stack.peripheralsWidget && stack.peripheralsWidget.eligible) {
            if(stack.separatePeripheralPages) {
                var sections = stack.peripheralsWidget.deviceSections
                for(var i = 0; i < sections.length; i++)
                    list.push(sections[i].label)
            } else {
                list.push(stack.peripheralsPage)
            }
        }
        return list
    }

    property string wanted: ""
    readonly property string current: pages.indexOf(wanted) !== -1 ? wanted : (pages.length > 0 ? pages[0] : "")
    onCurrentChanged: log.event("WidgetStack.page", "index=" + pages.indexOf(current) + " count=" + pages.length)
    readonly property bool showsMedia: !enabled || current === mediaPage
    readonly property bool showsDiscord: !enabled || current === discordPage
    readonly property bool showsPeripherals: !enabled || (current !== "" && current !== mediaPage && current !== discordPage)
    readonly property string activeSection: enabled && showsPeripherals && separatePeripheralPages ? current : ""

    readonly property int frameWidth: Math.max(mediaWidget ? mediaWidget.naturalWidth : 0,
                                               peripheralsWidget ? (separatePeripheralPages
                                                   ? peripheralsWidget.widestSectionWidth : peripheralsWidget.allSectionsWidth) : 0,
                                               discordWidget && discordWidget.eligible ? discordWidget.naturalWidth : 0)
    readonly property int frameHeight: Math.max(mediaWidget ? mediaWidget.naturalHeight : 0,
                                                peripheralsWidget ? peripheralsWidget.naturalHeight : 0,
                                                discordWidget && discordWidget.eligible ? discordWidget.naturalHeight : 0)

    property int lastStep: 1

    property bool cooldown: false
    property Timer cooldownTimer: Timer {
        interval: 280
        onTriggered: stack.cooldown = false
    }

    function cycle(step) {
        if(pages.length < 2 || stack.cooldown)
            return
        var i = pages.indexOf(current)
        lastStep = step > 0 ? 1 : -1
        wanted = pages[(i + step + pages.length) % pages.length]
        stack.cooldown = true
        cooldownTimer.restart()
    }
}
