import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import Quickshell
import Quickshell.Io
import qs.Commons
import qs.Commons as Commons
import qs.Ui

// The flask in the bar and the panel it opens. The wallpaper owns the settings: it sends all of them on a
// socket at each visit and after each change, and hears {"mood": 0.7}. See control.c.
Panel {
  id: root
  moduleName: "vivarium.panel"
  ipcTarget: "vivarium.panel"
  implicitWidth: button.implicitWidth
  implicitHeight: button.implicitHeight

  readonly property color foreground: bar ? bar.foreground : Commons.Color.foreground
  readonly property color faded: Util.alpha(foreground, .7)
  readonly property string fontFamily: bar ? bar.fontFamily : Style.font.family

  // The words and pictures are beside the folder of this file, whose name changes with each version: a shell
  // still running the old code after an upgrade finds them.
  Commons.Translations { id: strings; directory: Qt.resolvedUrl("../i18n") }
  function picture(name) { return Qt.resolvedUrl("../pictures/" + name + ".png") }
  function percent(share) { return strings.t("percent").arg(Commons.I18n.formatNumber(Math.round(share * 100))) }

  // ---- The settings, under the names they have on the socket -----------------------------------------------
  property bool shown: false
  property bool paused: false
  property bool resting: false       // paused by the battery
  property real speed: 1
  property real crowd: .16
  property real tall: 80             // cells in the height of the screen: fewer makes bigger creatures
  property int ground: 0
  property int tool: 0
  property int scene: 0
  property real mood: .5
  property real dim: 0
  property real shade: .73
  property int species: 4095         // one bit each
  property bool restOnBattery: true
  property int tab: 0

  readonly property bool online: link.connected
  readonly property string mode: !online ? "offline" : !shown ? "off" : resting ? "resting" : paused ? "paused" : "alive"

  function receive(line) {
    var state = null
    try { state = JSON.parse(line) } catch (e) { return }
    if (!Util.isPlainObject(state)) return
    misses = 0
    for (var name in state) if (typeof state[name] === typeof root[name]) root[name] = state[name]
  }

  function say(name, value) {
    var wish = {}
    wish[name] = value
    link.write(JSON.stringify(wish) + "\n")
    link.flush()
  }

  // The control moves at once. The wallpaper answers with what it kept.
  function change(name, value) {
    if (!online || root[name] === value) return
    root[name] = value
    say(name, value)
  }

  // `connected` is assigned, never bound. A refused attempt only emits error(), hence the timer: while the panel
  // is closed, it is less and less in a hurry until the wallpaper answers.
  Socket {
    id: link
    path: Quickshell.env("XDG_RUNTIME_DIR") + "/vivarium.sock"
    connected: true
    parser: SplitParser { onRead: function(line) { root.receive(line) } }
  }

  property int misses: 0
  Timer {
    interval: root.opened ? 1000 : Math.min(30000, 2000 * Math.pow(2, root.misses))
    repeat: true
    running: !link.connected
    onTriggered: { root.misses++; link.connected = true }
  }

  // Whether the wallpaper starts with the session is not its own affair: systemd keeps that, and may be told elsewhere.
  property bool atLogin: false
  Process {
    id: loginProbe
    command: ["systemctl", "--user", "--quiet", "is-enabled", "vivarium.service"]
    onExited: function(code) { root.atLogin = code === 0 }
  }
  Process {
    id: loginSwitch
    command: ["systemctl", "--user", "--quiet", root.atLogin ? "enable" : "disable", "vivarium.service"]
    onExited: loginProbe.running = true
  }
  function startAtLogin(on) {
    if (atLogin === on || loginSwitch.running) return
    atLogin = on
    loginSwitch.running = true
  }

  // Speed and size double at each unit of their sliders, with a notch in the middle.
  readonly property var dials: ({
    speed: { from: -2, to: 2, step: .25,
             read: function(v) { return Math.log2(v) },
             write: function(x) { return Math.abs(x) < .08 ? 1 : Math.pow(2, x) },
             text: function(v) { return strings.t("times").arg(Commons.I18n.formatNumber(Math.round(v * 100) / 100)) } },
    crowd: { from: .05, to: .30, step: .01, read: plain, write: plain, text: function(v) { return percent(v / .16) } },
    tall: { from: -.8, to: .8, step: .1,
            read: function(v) { return -Math.log2(v / 80) },
            write: function(x) { return Math.abs(x) < .04 ? 80 : 80 * Math.pow(2, -x) },
            text: function(v) { return percent(80 / v) } },
    mood: { from: 0, to: 1, step: .05, read: plain, write: plain, text: percent },
    dim: { from: 0, to: 1, step: .05, read: plain, write: plain, text: percent },
    shade: { from: 0, to: 1, step: .05, read: opposite, write: opposite, text: function(v) { return percent(1 - v) } }
  })
  function plain(v) { return v }
  function opposite(v) { return 1 - v }

  // The same icons as on the Mac, from Omarchy's font and in the colour of the theme.
  readonly property var icons: ({
    "tab.world": "\u{F059F}", "tab.creatures": "\u{F0ED6}", "tab.mouse": "\u{F037D}", "tab.desktop": "\u{F0379}",
    speed: "\u{F04C5}", scene: "\u{F0976}", ground: "\u{F02F5}", dim: "\u{F0F65}",
    species: "\u{F032A}", crowd: "\u{F0849}", tall: "\u{F0616}", mood: "\u{F0E0C}",
    mouse: "\u{F0CFD}", shade: "\u{F1513}", battery: "\u{F0080}", login: "\u{F0425}"
  })

  // Same order as on the Mac, whatever the numbers of the tools.
  readonly property var tools: [
    { id: 0, icon: "\u{F004C}" }, { id: 5, icon: "\u{F02C7}" }, { id: 1, icon: "\u{F0044}" },
    { id: 2, icon: "\u{F032A}" }, { id: 3, icon: "\u{F03EB}" }, { id: 6, icon: "\u{F01FE}" }, { id: 4, icon: "\u{F073A}" }
  ]
  readonly property bool bare: ground === 0      // the only walls are those drawn by hand
  readonly property int speciesCount: 12
  function lives(i) { return ((species >> i) & 1) === 1 }
  function population() {
    var n = 0
    for (var i = 0; i < speciesCount; i++) if (lives(i)) n++
    return n
  }

  // ---- One cursor for the keyboard and the mouse -------------------------------------------------------------
  // The rows from top to bottom. A row of several items has a number of columns, and goes on over several lines.
  readonly property var tabs: ["world", "creatures", "mouse", "desktop"]
  readonly property string page: tabs[tab]
  readonly property var pageRows: ({
    world: [{ name: "scene", count: 3, columns: 3 }, { name: "ground", count: 3, columns: 3 }, { name: "dim" }, { name: "again", count: bare ? 1 : 2, columns: bare ? 1 : 2 }],
    creatures: [{ name: "species", count: speciesCount, columns: 4 }, { name: "crowd" }, { name: "tall" }, { name: "mood" }],
    mouse: [{ name: "tool", count: tools.length, columns: 1 }].concat(bare ? [{ name: "wipe" }] : []),
    desktop: [{ name: "shade" }, { name: "shadeReset" }, { name: "battery" }, { name: "login" }, { name: "reset" }]
  })
  readonly property var rows: !online ? [{ name: "start" }]
    : [{ name: "power", count: 2, columns: 2 }, { name: "speed" }, { name: "tabs", count: tabs.length, columns: tabs.length }].concat(pageRows[page])
  property bool cursorActive: false
  property string cursorRow: "tabs"
  property int cursorIndex: 0
  property real keyed: 0             // when the keyboard last moved it, or 0 if the mouse did

  function under(row, index) { return cursorActive && cursorRow === row && cursorIndex === index }
  function point(row, index) {       // the mouse is on it
    if (Date.now() - keyed < 150) return     // it is the panel that has moved, under a mouse at rest
    keyed = 0
    cursorActive = true
    cursorRow = row
    cursorIndex = index
  }

  // Where to land when the cursor enters a row: on the choice already made.
  function landing(row, down) {
    switch (row.name) {
    case "tabs": return tab
    case "scene": return scene
    case "ground": return ground
    case "tool": return tools.findIndex(function(t) { return t.id === root.tool })
    case "power": return 1
    default: return down || !row.count ? 0 : row.count - row.columns
    }
  }

  function moveCursor(dx, dy) {
    keyed = Date.now()
    var at = Math.max(0, rows.findIndex(function(r) { return r.name === root.cursorRow }))
    var row = rows[at], count = row.count || 1, columns = row.columns || 1
    if (!cursorActive || row.name !== cursorRow) {
      cursorRow = row.name
      cursorIndex = Math.min(cursorIndex, count - 1)
      cursorActive = true
    } else if (dy !== 0) {
      var next = cursorIndex + dy * columns, other = rows[at + dy]
      if (next >= 0 && next < count) cursorIndex = next
      else if (other) {
        cursorIndex = landing(other, dy > 0)
        cursorRow = other.name
      }
    } else if (dials[row.name]) {
      var dial = dials[row.name], x = dial.read(root[row.name]) + dx * dial.step
      change(row.name, dial.write(Util.clamp(x, dial.from, dial.to)))
    } else if (row.name === "battery") {
      change("restOnBattery", dx > 0)
    } else if (row.name === "login") {
      startAtLogin(dx > 0)
    } else if (columns > 1) {
      cursorIndex = row.name === "power" && !shown ? 1 : Util.clamp(cursorIndex + dx, 0, count - 1)
      if (row.name === "tabs") change("tab", cursorIndex)
    }
    if (cursorRow === "power" && panel.loadedContent) panel.loadedContent.flick.contentY = 0     // the way to the header
  }

  function activate(row, index) {
    switch (row) {
    case "start": Quickshell.execDetached(["vivarium", "on"]); break
    case "power": if (index === 1) change("shown", !shown); else if (shown) change("paused", !paused); break
    case "tabs": change("tab", index); break
    case "scene": change("scene", index); break
    case "ground": change("ground", index); break
    case "again": if (index === 0) say("renew", true); else if (!bare) say("wipe", true); break
    case "wipe": say("wipe", true); break
    case "species": change("species", species ^ (1 << index)); break
    case "tool": change("tool", tools[index].id); break
    case "shadeReset": change("shade", .73); break
    case "battery": change("restOnBattery", !restOnBattery); break
    case "login": startAtLogin(!atLogin); break
    case "reset": asking = true; break
    }
  }

  property bool asking: false        // whether to lose every setting: a single click must not

  onOnlineChanged: if (!online) asking = false
  onOpenedChanged: {
    asking = false
    if (!opened) return
    loginProbe.running = true
    if (!online) link.connected = true
    cursorActive = false
    cursorRow = "tabs"
    cursorIndex = tab
    if (panel.loadedContent) panel.loadedContent.flick.contentY = 0
  }

  // On a screen too short for the panel, the keyboard brings its target into view.
  function reveal(item) {
    if (!keyed || !panel.loadedContent) return
    var flick = panel.loadedContent.flick, top = item.mapToItem(panel.loadedContent.column, 0, 0).y
    if (top < flick.contentY) flick.contentY = top
    else if (top + item.height > flick.contentY + flick.height) flick.contentY = top + item.height - flick.height
  }

  // ---- Pieces --------------------------------------------------------------------------------------------------
  component Words: Text {
    textFormat: Text.PlainText
    color: root.foreground
    font.family: root.fontFamily
    font.pixelSize: Style.font.body
    elide: Text.ElideRight
  }

  component Note: Words {
    width: parent ? parent.width : 0
    horizontalAlignment: Text.AlignLeft      // written out, it is mirrored with the rest in Arabic or in Hebrew
    color: root.faded
    font.pixelSize: Style.font.bodySmall
    wrapMode: Text.WordWrap
  }

  component Spot: CursorSurface {     // anything the cursor can be on
    id: spot
    property string row: ""
    property int index: 0
    foreground: root.foreground
    hasCursor: root.under(row, index)
    onHasCursorChanged: if (hasCursor) root.reveal(spot)
    MouseArea {
      anchors.fill: parent
      hoverEnabled: true
      cursorShape: Qt.PointingHandCursor
      onContainsMouseChanged: if (containsMouse) root.point(spot.row, spot.index)
      onClicked: root.activate(spot.row, spot.index)
    }
  }

  component Mark: Words {             // an icon, in a column of its own
    width: Style.space(22)
    horizontalAlignment: LayoutMirroring.enabled ? Text.AlignHCenter : Text.AlignLeft     // on the right, it would be cut
    font.pixelSize: Style.font.icon
  }

  component OnOff: Spot {             // a whole line to click, with its switch at the end
    id: line
    property alias checked: state.checked
    width: parent ? parent.width : 0
    height: Style.space(34)
    Mark {
      id: sign
      anchors.left: parent.left
      anchors.leftMargin: Style.space(6)
      anchors.verticalCenter: parent.verticalCenter
      text: root.icons[line.row]
    }
    Words {
      anchors.left: sign.right
      anchors.right: state.left
      anchors.verticalCenter: parent.verticalCenter
      horizontalAlignment: Text.AlignLeft
      text: strings.t(line.row)
    }
    ToggleSwitch {
      id: state
      anchors.right: parent.right
      anchors.rightMargin: Style.space(6)
      anchors.verticalCenter: parent.verticalCenter
      interactive: false
      foreground: root.foreground
    }
  }

  component Section: Item {
    id: section
    required property string name
    property alias value: figure.text
    width: parent ? parent.width : 0
    implicitHeight: header.implicitHeight
    Mark {
      id: mark
      anchors.left: parent.left
      anchors.verticalCenter: header.verticalCenter
      color: header.color
      text: root.icons[section.name]
    }
    PanelSectionHeader {
      id: header
      anchors.left: mark.right
      foreground: root.foreground
      fontFamily: root.fontFamily
      text: strings.t(section.name)
    }
    PanelSectionHeader {
      id: figure
      anchors.right: parent.right
      foreground: root.foreground
      fontFamily: root.fontFamily
    }
  }

  component Dial: Column {
    id: dial
    required property string name
    readonly property var scale: root.dials[name]
    width: parent ? parent.width : 0
    spacing: Style.space(2)

    Section {
      name: dial.name
      value: dial.scale.text(dial.scale.write(slider.liveValue))
    }

    CursorSurface {
      width: parent.width
      height: slider.implicitHeight + Style.spacing.controlGap
      foreground: root.foreground
      hasCursor: root.under(dial.name, 0)
      onHasCursorChanged: if (hasCursor) root.reveal(dial)
      HoverHandler { id: over; onHoveredChanged: if (hovered) root.point(dial.name, 0) }
      PanelToolTip { visible: over.hovered && dial.name === "mood"; text: strings.t("mood." + Math.min(4, Math.floor(root.mood * 5))) }

      PanelSlider {
        id: slider
        bar: root.bar
        anchors.fill: parent
        anchors.leftMargin: Style.space(4)
        anchors.rightMargin: Style.space(4)
        minimum: dial.scale.from
        maximum: dial.scale.to
        step: dial.scale.step
        value: dial.scale.read(root[dial.name])
        onMoved: function(x) { root.change(dial.name, dial.scale.write(x)) }
      }
      MouseArea {                     // on a screen too short for the panel, the wheel scrolls instead of changing values
        anchors.fill: parent
        acceptedButtons: Qt.NoButton
        enabled: !!panel.loadedContent && panel.loadedContent.flick.interactive
        onWheel: function(e) { Util.wheelScroll(panel.loadedContent.flick, e, Style.space(60)) }
      }
    }
  }

  component Choices: Column {         // pictures with a name under each
    id: choices
    required property string name
    property alias value: title.value
    property alias columns: grid.columns
    property int count: 3
    property real aspect: .6
    property bool whole: false
    property var pictureOf: function(i) { return "" }
    property var chosen: function(i) { return false }
    width: parent ? parent.width : 0
    spacing: Style.space(6)

    Section { id: title; name: choices.name }

    Grid {
      id: grid
      width: parent.width
      columns: 3
      spacing: Style.spacing.md

      Repeater {
        model: choices.count

        Spot {
          id: tile
          required index
          readonly property real inset: Style.space(4)
          row: choices.name
          width: (grid.width - grid.spacing * (grid.columns - 1)) / grid.columns
          height: view.height + name.implicitHeight + inset * 3
          current: choices.chosen(index)

          SizedImage {
            id: view
            x: tile.inset
            y: tile.inset
            width: tile.width - 2 * tile.inset
            height: Math.round(width * choices.aspect)
            crop: !choices.whole
            url: choices.visible ? root.picture(choices.pictureOf(tile.index)) : ""
            opacity: !choices.whole || tile.current ? 1 : tile.hasCursor ? .7 : .3
            Behavior on opacity { NumberAnimation { duration: Style.duration(120) } }
          }

          Words {
            id: name
            anchors.top: view.bottom
            anchors.topMargin: tile.inset
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            font.pixelSize: Style.font.bodySmall
            color: tile.current || tile.hasCursor ? root.foreground : root.faded
            text: strings.t(choices.name + "." + tile.index)
          }
        }
      }
    }
  }

  component Push: Button {
    id: push
    property string row: ""
    property int index: 0
    foreground: root.foreground
    fontFamily: root.fontFamily
    fontSize: Style.font.bodySmall
    bordered: true
    opacity: enabled ? 1 : .4
    hasCursor: root.under(row, index)
    onHasCursorChanged: if (hasCursor) root.reveal(push)
    onHovered: function(on) { if (on && enabled) root.point(row, index) }
    onClicked: root.activate(row, index)
  }

  component Page: Column {
    required property string name
    visible: root.online && root.page === name
    width: parent ? parent.width : 0
    spacing: parent ? parent.spacing : 0
    // A bar at the bottom or on a side holds the other end of the panel. All pages are as tall there, as on macOS, and in a
    // panel that has been scrolled, or the tabs would move away under the mouse and a second click fall on something else.
    height: panel.barPos === "top" && !flick.contentY ? implicitHeight : Math.max(implicitHeight, creatures.implicitHeight)
  }

  // ---- The icon --------------------------------------------------------------------------------------------------
  BarIconButton {
    id: button
    anchors.fill: parent
    bar: root.bar
    // A flask, a pause, or a crossed-out flask.
    text: root.mode === "alive" ? "\u{F0096}" : root.online && root.shown ? "\u{F03E5}" : "\u{F13F7}"
    tooltipText: strings.t("tooltip." + (root.online ? root.mode : "off"))
    onPressed: function(mouseButton) {
      if (mouseButton === Qt.RightButton && root.online && root.shown) root.change("paused", !root.paused)
      else root.toggle()
    }
  }

  // ---- The panel -------------------------------------------------------------------------------------------------
  KeyboardPanel {
    id: panel
    anchorItem: button
    owner: root
    bar: root.bar
    open: root.opened
    focusTarget: panel.loadedContent
    contentWidth: panel.fittedContentWidth(Style.space(400))
    contentHeight: panel.fittedContentHeight(panel.loadedContentHeight)

    content: PanelKeyCatcher {
      id: keys
      property alias flick: flick
      property alias column: column
      anchors.fill: parent
      implicitHeight: column.implicitHeight
      blocked: root.asking
      onMoveRequested: function(dx, dy) { root.moveCursor(dx, dy) }
      onActivateRequested: if (root.cursorActive) root.activate(root.cursorRow, root.cursorIndex)
      onCloseRequested: root.close()
      onTabRequested: function(direction) { root.switchPanel(direction) }

      Flickable {
        id: flick
        anchors.fill: parent
        contentWidth: width
        contentHeight: column.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.VerticalFlick
        interactive: contentHeight > height + 1     // the text has fractions of a pixel, the card has none
        ScrollBar.vertical: ScrollBar { policy: flick.interactive ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }

        Column {
          id: column
          width: flick.width
          spacing: Style.space(12)

          PanelHero {
            width: parent.width
            title: "Vivarium"
            meta: strings.t("state." + root.mode)
            foreground: root.foreground
            fontFamily: root.fontFamily
            iconOpacity: root.mode === "alive" ? 1 : .5
            iconComponent: Words { text: "\u{F0096}"; font.pixelSize: Style.font.display }
            trailingControl: Row {
              visible: root.online
              spacing: Style.space(8)
              PanelActionButton {
                anchors.verticalCenter: parent.verticalCenter
                enabled: root.shown
                opacity: enabled ? 1 : .6      // Omarchy darkens it: on a light theme, it would stand out more than before
                iconText: root.paused ? "\u{F040A}" : "\u{F03E4}"
                tooltipText: strings.t(root.paused ? "resume" : "pause")
                foreground: root.foreground
                fontFamily: root.fontFamily
                hasCursor: root.under("power", 0)
                onHovered: function(on) { if (on) root.point("power", 0) }
                onClicked: root.activate("power", 0)
              }
              ToggleSwitch {
                anchors.verticalCenter: parent.verticalCenter
                checked: root.shown
                foreground: root.foreground
                hasCursor: root.under("power", 1)
                onHovered: function(on) { if (on) root.point("power", 1) }
                onToggled: root.activate("power", 1)
              }
            }
          }

          PanelSeparator { foreground: root.foreground }

          Push {
            visible: !root.online
            width: parent.width
            row: "start"
            iconText: "\u{F040A}"
            text: strings.t("start")
          }

          Dial { visible: root.online; name: "speed" }

          RowLayout {
            visible: root.online
            width: parent.width
            spacing: Style.space(6)
            Repeater {
              model: root.tabs
              Push {
                required index
                required property string modelData
                row: "tabs"
                Layout.fillWidth: true
                horizontalPadding: Style.space(4)
                iconText: root.icons["tab." + modelData]
                text: strings.t("tab." + modelData)
                selected: root.tab === index
              }
            }
          }

          // ---- World ----
          Page {
            name: "world"

            Choices {
              name: "scene"
              pictureOf: function(i) { return "preview-" + i + "-0" }
              chosen: function(i) { return root.scene === i }
            }
            Choices {
              name: "ground"
              pictureOf: function(i) { return "preview-" + root.scene + "-" + i }
              chosen: function(i) { return root.ground === i }
            }
            Dial { name: "dim" }
            Row {
              width: parent.width
              spacing: Style.space(6)
              Push {
                row: "again"
                width: (parent.width - parent.spacing) / 2
                iconText: "\u{F0674}"
                text: strings.t("renew")
                tooltipText: strings.t("renew.hint")
              }
              Push {
                row: "again"
                index: 1
                width: (parent.width - parent.spacing) / 2
                enabled: !root.bare
                iconText: "\u{F0450}"
                text: strings.t("relief")
                tooltipText: strings.t("relief.hint")
              }
            }
          }

          // ---- Creatures ----
          Page {
            id: creatures
            name: "creatures"

            Choices {
              name: "species"
              value: strings.t("species.count").arg(Commons.I18n.formatNumber(root.population())).arg(Commons.I18n.formatNumber(root.speciesCount))
              count: root.speciesCount
              columns: 4
              whole: true
              aspect: panel.availableCardHeight < Style.space(728) ? .5 : .72     // smaller, the whole page fits on a 1080p laptop
              pictureOf: function(i) { return "specimen-" + (i + 1) }
              chosen: function(i) { return root.lives(i) }
              // Always as tall as the longest description, so that nothing moves under the mouse.
              Item {
                width: parent.width
                height: metrics.lineSpacing * 4
                FontMetrics { id: metrics; font: fact.font }
                Note {
                  id: fact
                  text: strings.t(root.cursorActive && root.cursorRow === "species" ? "fact." + root.cursorIndex : "species.hint")
                }
              }
            }
            Dial { name: "crowd" }
            Dial { name: "tall" }
            Dial { name: "mood" }
          }

          // ---- Mouse ----
          Page {
            name: "mouse"

            Column {
              width: parent.width
              spacing: Style.space(6)

              Section { name: "mouse" }
              Repeater {
                model: root.tools
                Spot {
                  id: way
                  required index
                  required property var modelData
                  row: "tool"
                  width: parent.width
                  height: labels.implicitHeight + Style.space(14)
                  current: root.tool === modelData.id

                  Words {
                    id: glyph
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    width: Style.space(40)
                    horizontalAlignment: Text.AlignHCenter
                    font.pixelSize: Style.font.iconLarge
                    text: way.modelData.icon
                  }
                  Column {
                    id: labels
                    anchors.left: glyph.right
                    anchors.right: parent.right
                    anchors.rightMargin: Style.space(8)
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: Style.space(2)
                    Words { width: parent.width; horizontalAlignment: Text.AlignLeft; text: strings.t("tool." + way.modelData.id) }
                    Note { text: strings.t("tool.hint." + way.modelData.id) }
                  }
                }
              }
            }
            Push {
              visible: root.bare
              width: parent.width
              row: "wipe"
              iconText: "\u{F0A7A}"
              text: strings.t("wipe")
              tooltipText: strings.t("wipe.hint")
            }
          }

          // ---- Desktop ----
          Page {
            name: "desktop"

            Dial { name: "shade" }
            Note { text: strings.t("shade.hint") }
            Push {
              row: "shadeReset"
              anchors.left: parent.left
              iconText: "\u{F099B}"
              text: strings.t("shade.reset").arg(root.percent(.27))
            }
            PanelSeparator { foreground: root.foreground }
            OnOff { row: "battery"; checked: root.restOnBattery }
            Note { text: strings.t("battery.hint") }
            OnOff { row: "login"; checked: root.atLogin }
            PanelSeparator { foreground: root.foreground }
            Push {
              row: "reset"
              width: parent.width
              iconText: "\u{F099B}"
              text: strings.t("reset")
            }
          }
        }
      }

      ConfirmDialog {
        anchors.fill: parent
        opened: root.asking
        message: strings.t("reset.ask") + "\n\n" + strings.t("reset.note")
        cancelText: strings.t("cancel")
        confirmText: strings.t("reset.yes")
        foreground: root.foreground
        background: Commons.Color.popups.background
        fontFamily: root.fontFamily
        onOpenedChanged: {
          selectedIndex = 1          // Return says yes, as in the other questions of Omarchy
          if (opened) forceActiveFocus()
          else keys.forceActiveFocus()
        }
        Keys.onPressed: function(event) {
          if (!event.isAutoRepeat) handleKey(event)        // the key that asked may still be down
          event.accepted = true
        }
        onCanceled: root.asking = false
        onConfirmed: {
          root.asking = false
          root.say("reset", true)
        }
      }
    }
  }
}
