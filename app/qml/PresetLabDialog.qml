import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

Dialog {
    id: lab
    title: "Preset Lab — Create & Compile Keyboard Preset"
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent ? parent.width - 48 : 820, 840)
    height: Math.min(parent ? parent.height - 48 : 590, 600)
    padding: 16
    standardButtons: Dialog.Close

    // Theme colours passed from Main.qml
    property color colText: palette.windowText
    property color colMuted: Qt.rgba(colText.r, colText.g, colText.b, 0.56)
    property color colBorder: Qt.rgba(colText.r, colText.g, colText.b, 0.14)
    property color colBorderSoft: Qt.rgba(colText.r, colText.g, colText.b, 0.08)
    property color colAccent: palette.highlight

    signal toastRequested(string message, bool isError)
    signal previewPresetRequested(string deviceId)

    // Wizard state
    property int stepIndex: 0
    property var hidDevices: []

    // Step 1: Identity & Specs
    property string kbName: ""
    property string vendorId: ""
    property string productId: ""
    property string backendKind: "via"
    property int keyRows: 5
    property int targetWidth: 1596
    property string viaJsonPath: ""

    // Optional technical specs
    property string specLayout: ""
    property string specConnectivity: ""
    property string specBattery: ""
    property string specCase: ""
    property string specMounting: ""
    property string specSwitches: ""
    property string specPolling: ""

    // Step 2: Nano Banana Hardware Spec Form
    property int nbLedIndex: 0
    property int nbKeycapIndex: 0
    property int nbPlateIndex: 0
    property int nbCaseIndex: 0
    property string nbExtra: "none"

    readonly property var nbLedOptions: [
        "south-facing (bottom edge of each key)",
        "north-facing (top edge of each key)",
        "side-lit / per-key underglow"
    ]
    readonly property var nbKeycapOptions: [
        "opaque PBT/ABS (no light through tops)",
        "shine-through legends (light through legends + gaps)",
        "pudding (translucent lower skirts, opaque tops)",
        "frosted / clear polycarbonate (full key glow)"
    ]
    readonly property var nbPlateOptions: [
        "white / reflective",
        "frosted polycarbonate",
        "brass / metallic",
        "dark / black"
    ]
    readonly property var nbCaseOptions: [
        "opaque matte aluminum",
        "opaque plastic",
        "frosted acrylic / translucent polycarbonate"
    ]

    // Step 3: Source layer paths
    property string pathBase: ""
    property string pathKeys: ""
    property string pathIdmap: ""
    property string pathGlow: ""
    property string pathNormal: ""
    property string pathMask: ""

    // Step 4: Build state
    property bool building: false
    property bool buildOk: false
    property string builtDeviceId: ""
    property string builtPresetDir: ""
    property string buildLog: ""
    property int previewBust: 0

    readonly property string computedId: {
        function norm(s) {
            var t = (s || "").trim().toLowerCase();
            if (t.indexOf("0x") === 0) t = t.slice(2);
            if (!/^[0-9a-f]{1,4}$/.test(t)) return "";
            while (t.length < 4) t = "0" + t;
            return t;
        }
        var v = norm(vendorId), p = norm(productId);
        return (v && p) ? (v + "_" + p) : "";
    }

    readonly property bool requiredLayersReady:
        pathBase.length > 0 && pathKeys.length > 0 && pathIdmap.length > 0 &&
        pathGlow.length > 0 && pathNormal.length > 0

    function openLab() {
        hidDevices = bridge.detectedHidDevices();
        if (kbName.length === 0 && bridge.hasDevice) {
            prefillFromActiveDevice();
        }
        open();
    }

    function prefillFromActiveDevice() {
        if (!bridge.hasDevice) return;
        kbName = bridge.deviceName;
        var parts = bridge.deviceId.split("_");
        if (parts.length === 2) {
            vendorId = "0x" + parts[0];
            productId = "0x" + parts[1];
        }
        backendKind = bridge.backendKind || "via";
        keyRows = (bridge.deviceId === "05ac_024f") ? 6 : 5;
        toastRequested("Filled from " + bridge.deviceName, false);
    }

    function applyScannedFolder(folderUrl) {
        var found = bridge.scanSourceFolder(folderUrl);
        var count = 0;
        if (found.base) { pathBase = found.base; count++; }
        if (found.keys) { pathKeys = found.keys; count++; }
        if (found.idmap) { pathIdmap = found.idmap; count++; }
        if (found.glow) { pathGlow = found.glow; count++; }
        if (found.normal) { pathNormal = found.normal; count++; }
        if (found.mask) { pathMask = found.mask; count++; }
        if (found.viaJson) { viaJsonPath = found.viaJson; count++; }
        if (found.manifest) {
            var m = found.manifest;
            if (m.name && !kbName) kbName = m.name;
            if (m.vendorId && !vendorId) vendorId = m.vendorId;
            if (m.productId && !productId) productId = m.productId;
            if (m.backend) backendKind = m.backend;
            if (m.rows) keyRows = m.rows;
        }
        toastRequested(count > 0 ? ("Auto-filled " + count + " file(s) from folder") : "No matching PNG layers found in that folder", count === 0);
    }

    function buildSpecBlock() {
        return "KEYBOARD HARDWARE SPEC (follow strictly for all lighting & geometry passes):\n"
             + "- Model & layout:        " + (kbName || "Custom mechanical keyboard") + (specLayout ? (", " + specLayout) : "") + "\n"
             + "- LED orientation:       " + nbLedOptions[nbLedIndex] + "\n"
             + "- Keycap type:           " + nbKeycapOptions[nbKeycapIndex] + "\n"
             + "- Switch plate finish:   " + nbPlateOptions[nbPlateIndex] + "\n"
             + "- Case material:         " + nbCaseOptions[nbCaseIndex] + "\n"
             + "- Extra hardware:        " + (nbExtra.trim() || "none");
    }

    function promptForLayer(kind) {
        if (kind === "spec") return buildSpecBlock();
        if (kind === "base") {
            return "Remove the background completely from the attached top-down keyboard image and output a clean transparent PNG (RGBA) at the exact same resolution and framing. Keep only the keyboard chassis, keycaps, and any knobs or badges. Remove all desk surfaces, drop shadows, and outer glow. Do not crop, resize, rotate, or alter any keycap, legend, or colour.";
        }
        if (kind === "keys") {
            return "Using the attached base.png at the exact same resolution, framing, and pixel alignment, isolate ONLY the keycaps on a completely transparent background (RGBA PNG). Remove the entire keyboard case, bezel, plate, rotary knobs, badges, and gaps between keys so only the individual keycaps remain with crisp, accurate edges. Do not move, resize, redraw, or re-render any keycap or legend.";
        }
        if (kind === "idmap") {
            return "Using the attached base.png at the exact same resolution and pixel alignment, replace the image with a flat, unshaded per-key ID map. Make the background, keyboard case, knobs/badges, and all gaps between keys pure white (#FFFFFF) or transparent. Fill every individual keycap's full silhouette with one solid, flat, saturated colour — use a distinct hue from its neighbours so adjacent keys never share a colour. No gradients, no shading, no lighting, no anti-aliased halos, no outlines, and no text or legends. Do not move, resize, or merge any keys.";
        }
        if (kind === "glow") {
            return buildSpecBlock() + "\n\n"
                 + "Using the attached base.png at the exact same resolution and pixel alignment, and following the KEYBOARD HARDWARE SPEC above, generate ONLY the white RGB lighting pass on a transparent background (RGBA PNG). Imagine every key's LED is set to pure white (#FFFFFF) at full brightness:\n"
                 + "- Bias each key's brightest hotspot toward the specified LED orientation (bottom edge for south-facing, top edge for north-facing).\n"
                 + "- Show soft white light peeking out of the switch gaps, reflecting off the switch plate, and wrapping onto the lower keycap skirts and inner case walls.\n"
                 + "- Match the specified keycap type: keep flat keycap tops completely transparent for opaque keycaps; illuminate ONLY the legends for shine-through keycaps; illuminate translucent skirts/bodies for pudding or clear keycaps.\n"
                 + "- Keep the outer background and any unlit hardware (knobs, badges) completely transparent.\n"
                 + "- Pure white (#FFFFFF) with varying alpha only — no colour tint, no keyboard texture, no dark shadows. Do not shift or resize any key.";
        }
        if (kind === "normal") {
            return "Using the attached base.png at the exact same resolution and pixel alignment, generate a clean tangent-space normal map (OpenGL convention: +X right in Red, +Y up in Green, +Z toward camera in Blue). Flat case surfaces, switch gaps, and flat keycap top faces must be neutral flat blue (128, 128, 255). Every keycap's four sloped bevel walls, concave dish (if any), and the recessed inner case walls must encode smooth outward-tilting normals. No diffuse colour, no shadows, no lighting, no texture grain, and no legends. Keep pixel-for-pixel alignment with base.png.";
        }
        return "Using the attached base.png at the exact same resolution and pixel alignment, output a clean black-and-white gap mask: pure black (#000000) ONLY in the dark recessed switch gaps between keycaps and around the inner case cutouts, and pure white (#FFFFFF) everywhere else (all keycaps and the outer case). No shading, no legends, no grey gradients.";
    }

    function startCompile() {
        building = true;
        buildOk = false;
        buildLog = "";
        bridge.compilePreset({
            name: kbName.trim() || computedId,
            vendorId: vendorId,
            productId: productId,
            backend: backendKind,
            rows: keyRows,
            width: targetWidth,
            viaJson: viaJsonPath,
            base: pathBase,
            keys: pathKeys,
            idmap: pathIdmap,
            glow: pathGlow,
            normal: pathNormal,
            mask: pathMask,
            specs: {
                layout: specLayout,
                connectivity: specConnectivity,
                battery: specBattery,
                caseMaterial: specCase,
                mounting: specMounting,
                switches: specSwitches,
                pollingRate: specPolling
            }
        });
    }

    function copyPrTemplate() {
        var id = builtDeviceId || computedId || "<vid>_<pid>";
        var name = kbName.trim() || id;
        var text = "## Add Keyboard Preset: " + name + " (`" + id + "`)\n\n"
                 + "- **USB ID**: `" + (vendorId || "0x0000") + ":" + (productId || "0x0000") + "`\n"
                 + "- **Backend**: `" + backendKind + "`\n"
                 + "- **Files included**: `keyboards/" + id + "/` (`manifest.json`, `art_base.png`, `art_slot.png`, `art_glow.png`, `art_normal.png`, `keyrects.json`" + (viaJsonPath ? ", `via.json`" : "") + ")\n"
                 + "- [x] Compiled & verified in Linux Keyboards Preset Lab\n";
        bridge.copyToClipboard(text);
        toastRequested("PR description copied to clipboard", false);
    }

    Connections {
        target: bridge
        function onPresetBuildLog(line) {
            lab.buildLog += (lab.buildLog.length > 0 ? "\n" : "") + line;
        }
        function onPresetBuildFinished(ok, devId, dir, msg) {
            lab.building = false;
            lab.buildOk = ok;
            lab.builtDeviceId = devId;
            lab.builtPresetDir = dir;
            if (ok) lab.previewBust++;
            lab.buildLog += (lab.buildLog.length > 0 ? "\n" : "") + (ok ? "✓ " : "✗ ") + msg;
            lab.toastRequested(msg, !ok);
        }
    }

    // File / folder pickers
    property string activeLayerTarget: ""
    FileDialog {
        id: layerFileDialog
        title: "Select image layer"
        nameFilters: ["Images (*.png *.jpg *.jpeg)", "All files (*)"]
        onAccepted: {
            var p = bridge.urlToLocalPath(selectedFile.toString());
            if (lab.activeLayerTarget === "base") lab.pathBase = p;
            else if (lab.activeLayerTarget === "keys") lab.pathKeys = p;
            else if (lab.activeLayerTarget === "idmap") lab.pathIdmap = p;
            else if (lab.activeLayerTarget === "glow") lab.pathGlow = p;
            else if (lab.activeLayerTarget === "normal") lab.pathNormal = p;
            else if (lab.activeLayerTarget === "mask") lab.pathMask = p;
        }
    }
    FileDialog {
        id: viaFileDialog
        title: "Select VIA layout JSON (via.json)"
        nameFilters: ["JSON files (*.json)", "All files (*)"]
        onAccepted: lab.viaJsonPath = bridge.urlToLocalPath(selectedFile.toString())
    }
    FolderDialog {
        id: sourceFolderDialog
        title: "Select folder containing Nano Banana PNG layers"
        onAccepted: lab.applyScannedFolder(selectedFolder.toString())
    }
    FolderDialog {
        id: exportPrDialog
        title: "Choose destination folder (or your linux-keyboard-presets clone)"
        onAccepted: {
            var out = bridge.exportPresetForPr(lab.builtDeviceId || lab.computedId, selectedFolder.toString());
            if (out.length > 0) {
                lab.toastRequested("Exported PR bundle to " + out, false);
                bridge.openPath(out);
            } else {
                lab.toastRequested("Export failed — compile the preset first", true);
            }
        }
    }

    // ------------------------------------------------------------------ Layout
    RowLayout {
        anchors.fill: parent
        spacing: 0

        // Left step rail
        ColumnLayout {
            Layout.preferredWidth: 176
            Layout.minimumWidth: 176
            Layout.maximumWidth: 176
            Layout.fillHeight: true
            Layout.rightMargin: 12
            spacing: 4

            Repeater {
                model: [
                    { title: "1. Identity & Specs", icon: "input-keyboard" },
                    { title: "2. Prompt Builder", icon: "document-edit" },
                    { title: "3. Source Layers", icon: "folder-pictures" },
                    { title: "4. Compile & PR", icon: "system-run" }
                ]
                delegate: ItemDelegate {
                    Layout.fillWidth: true
                    text: modelData.title
                    icon.name: modelData.icon
                    highlighted: lab.stepIndex === index
                    onClicked: lab.stepIndex = index
                }
            }

            Item { Layout.fillHeight: true }

            // Compact live status badge in rail
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: railCol.implicitHeight + 16
                radius: 8
                color: Qt.rgba(lab.colText.r, lab.colText.g, lab.colText.b, 0.05)
                border.color: lab.colBorderSoft
                border.width: 1

                ColumnLayout {
                    id: railCol
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 4
                    Label {
                        text: lab.computedId ? ("ID: " + lab.computedId) : "ID: not set"
                        font.family: "monospace"
                        font.pixelSize: 11
                        font.bold: lab.computedId.length > 0
                        color: lab.computedId ? lab.colText : lab.colMuted
                    }
                    Label {
                        readonly property int count:
                            (lab.pathBase ? 1 : 0) + (lab.pathKeys ? 1 : 0) + (lab.pathIdmap ? 1 : 0) +
                            (lab.pathGlow ? 1 : 0) + (lab.pathNormal ? 1 : 0)
                        text: "Layers: " + count + "/5 required"
                        font.pixelSize: 11
                        color: count === 5 ? "#34c759" : lab.colMuted
                    }
                }
            }
        }

        Rectangle { Layout.fillHeight: true; width: 1; color: lab.colBorderSoft }

        // Right content area + step footer
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 18
            spacing: 12

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                currentIndex: lab.stepIndex

                // ====================================================== Step 0: Identity & Specs
                ScrollView {
                    id: step0Scroll
                    clip: true
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                    ColumnLayout {
                        width: step0Scroll.availableWidth
                        spacing: 12

                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                text: "Keyboard Identity"
                                font.pixelSize: 15; font.bold: true
                                Layout.fillWidth: true
                            }
                            Button {
                                visible: bridge.hasDevice
                                icon.name: "input-keyboard"
                                text: "Use connected board"
                                onClicked: lab.prefillFromActiveDevice()
                            }
                        }

                        // Quick pick from detected HID devices
                        RowLayout {
                            Layout.fillWidth: true
                            visible: lab.hidDevices.length > 0
                            spacing: 8
                            Label { text: "Detected HID"; color: lab.colMuted; Layout.preferredWidth: 96 }
                            ComboBox {
                                Layout.fillWidth: true
                                model: {
                                    var out = ["Pick a plugged-in USB keyboard…"];
                                    for (var i = 0; i < lab.hidDevices.length; i++) {
                                        var d = lab.hidDevices[i];
                                        out.push(d.name + " (" + d.vidPid + ")");
                                    }
                                    return out;
                                }
                                onActivated: (idx) => {
                                    if (idx <= 0) return;
                                    var d = lab.hidDevices[idx - 1];
                                    lab.kbName = d.name;
                                    var vp = d.vidPid.split(":");
                                    if (vp.length === 2) {
                                        lab.vendorId = "0x" + vp[0];
                                        lab.productId = "0x" + vp[1];
                                    }
                                    lab.backendKind = (d.usage.indexOf("0xFF60") >= 0) ? "via" : "galaxy70";
                                }
                            }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 12
                            rowSpacing: 10

                            Label { text: "Keyboard name"; color: lab.colMuted }
                            TextField {
                                Layout.fillWidth: true
                                placeholderText: "e.g. Keychron Q1 Pro"
                                text: lab.kbName
                                onTextEdited: lab.kbName = text
                            }

                            Label { text: "USB VID / PID"; color: lab.colMuted }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                TextField {
                                    Layout.fillWidth: true
                                    placeholderText: "VID (e.g. 0x3434)"
                                    font.family: "monospace"
                                    text: lab.vendorId
                                    onTextEdited: lab.vendorId = text
                                }
                                TextField {
                                    Layout.fillWidth: true
                                    placeholderText: "PID (e.g. 0x0610)"
                                    font.family: "monospace"
                                    text: lab.productId
                                    onTextEdited: lab.productId = text
                                }
                            }

                            Label { text: "Backend & Rows"; color: lab.colMuted }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10
                                ComboBox {
                                    Layout.fillWidth: true
                                    model: ["via", "galaxy70"]
                                    currentIndex: lab.backendKind === "galaxy70" ? 1 : 0
                                    onActivated: (idx) => lab.backendKind = (idx === 1 ? "galaxy70" : "via")
                                }
                                Label { text: "Rows"; color: lab.colMuted }
                                SpinBox {
                                    from: 1; to: 10
                                    value: lab.keyRows
                                    onValueModified: lab.keyRows = value
                                }
                            }

                            Label { text: "VIA layout JSON"; color: lab.colMuted }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                TextField {
                                    Layout.fillWidth: true
                                    placeholderText: "Optional via.json for VIA keymap"
                                    text: lab.viaJsonPath
                                    onTextEdited: lab.viaJsonPath = text
                                }
                                Button {
                                    icon.name: "document-open"
                                    text: "Browse…"
                                    onClicked: viaFileDialog.open()
                                }
                            }
                        }

                        Rectangle { Layout.fillWidth: true; height: 1; color: lab.colBorderSoft }

                        Label {
                            text: "Optional Technical Specs (shown in Keyboard Info)"
                            font.pixelSize: 13; font.bold: true
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 12
                            rowSpacing: 8

                            Label { text: "Layout"; color: lab.colMuted }
                            TextField { Layout.fillWidth: true; placeholderText: "e.g. 75% (82 keys)"; text: lab.specLayout; onTextEdited: lab.specLayout = text }

                            Label { text: "Connectivity"; color: lab.colMuted }
                            TextField { Layout.fillWidth: true; placeholderText: "e.g. USB-C, 2.4 GHz, Bluetooth"; text: lab.specConnectivity; onTextEdited: lab.specConnectivity = text }

                            Label { text: "Battery"; color: lab.colMuted }
                            TextField { Layout.fillWidth: true; placeholderText: "e.g. 4000 mAh"; text: lab.specBattery; onTextEdited: lab.specBattery = text }

                            Label { text: "Case material"; color: lab.colMuted }
                            TextField { Layout.fillWidth: true; placeholderText: "e.g. CNC Aluminum"; text: lab.specCase; onTextEdited: lab.specCase = text }

                            Label { text: "Mounting"; color: lab.colMuted }
                            TextField { Layout.fillWidth: true; placeholderText: "e.g. Gasket mount"; text: lab.specMounting; onTextEdited: lab.specMounting = text }

                            Label { text: "Switches"; color: lab.colMuted }
                            TextField { Layout.fillWidth: true; placeholderText: "e.g. Hot-swappable 5-pin"; text: lab.specSwitches; onTextEdited: lab.specSwitches = text }

                            Label { text: "Polling rate"; color: lab.colMuted }
                            TextField { Layout.fillWidth: true; placeholderText: "e.g. 1000 Hz"; text: lab.specPolling; onTextEdited: lab.specPolling = text }
                        }
                    }
                }

                // ====================================================== Step 1: Nano Banana Prompt Builder
                ScrollView {
                    id: step1Scroll
                    clip: true
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                    ColumnLayout {
                        width: step1Scroll.availableWidth
                        spacing: 12

                        Label {
                            text: "Nano Banana Lighting Form & Prompts"
                            font.pixelSize: 15; font.bold: true
                        }
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            color: lab.colMuted
                            font.pixelSize: 12
                            text: "Describe your board's LEDs and keycaps below, then copy each ready-to-paste prompt into Nano Banana (always attach base.png for steps 2–6)."
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 12
                            rowSpacing: 8

                            Label { text: "LED orientation"; color: lab.colMuted }
                            ComboBox {
                                Layout.fillWidth: true
                                model: lab.nbLedOptions
                                currentIndex: lab.nbLedIndex
                                onActivated: (i) => lab.nbLedIndex = i
                            }

                            Label { text: "Keycap type"; color: lab.colMuted }
                            ComboBox {
                                Layout.fillWidth: true
                                model: lab.nbKeycapOptions
                                currentIndex: lab.nbKeycapIndex
                                onActivated: (i) => lab.nbKeycapIndex = i
                            }

                            Label { text: "Switch plate"; color: lab.colMuted }
                            ComboBox {
                                Layout.fillWidth: true
                                model: lab.nbPlateOptions
                                currentIndex: lab.nbPlateIndex
                                onActivated: (i) => lab.nbPlateIndex = i
                            }

                            Label { text: "Case material"; color: lab.colMuted }
                            ComboBox {
                                Layout.fillWidth: true
                                model: lab.nbCaseOptions
                                currentIndex: lab.nbCaseIndex
                                onActivated: (i) => lab.nbCaseIndex = i
                            }

                            Label { text: "Extra hardware"; color: lab.colMuted }
                            TextField {
                                Layout.fillWidth: true
                                placeholderText: "e.g. top-right rotary knob (unlit), side LED strip"
                                text: lab.nbExtra
                                onTextEdited: lab.nbExtra = text
                            }
                        }

                        Rectangle { Layout.fillWidth: true; height: 1; color: lab.colBorderSoft }

                        Label {
                            text: "One-Click Copy Prompts"
                            font.pixelSize: 13; font.bold: true
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 8
                            rowSpacing: 8

                            Repeater {
                                model: [
                                    { key: "spec", title: "0. Copy Hardware Spec block" },
                                    { key: "base", title: "1. base.png (cutout)" },
                                    { key: "keys", title: "2. keys.png (isolated caps)" },
                                    { key: "idmap", title: "3. idmap.png (colour IDs)" },
                                    { key: "glow", title: "4. glow.png (spec + glow)" },
                                    { key: "normal", title: "5. normal.png (bevel normals)" },
                                    { key: "mask", title: "6. mask.png (optional gaps)" }
                                ]
                                delegate: Button {
                                    Layout.fillWidth: true
                                    icon.name: "edit-copy"
                                    text: modelData.title
                                    onClicked: {
                                        bridge.copyToClipboard(lab.promptForLayer(modelData.key));
                                        lab.toastRequested("Copied prompt: " + modelData.title, false);
                                    }
                                }
                            }
                        }
                    }
                }

                // ====================================================== Step 2: Source Layers
                ScrollView {
                    id: step2Scroll
                    clip: true
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                    ColumnLayout {
                        width: step2Scroll.availableWidth
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                text: "Source Image Layers"
                                font.pixelSize: 15; font.bold: true
                                Layout.fillWidth: true
                            }
                            Button {
                                highlighted: true
                                icon.name: "folder-open"
                                text: "Auto-fill from folder…"
                                onClicked: sourceFolderDialog.open()
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            color: lab.colMuted
                            font.pixelSize: 12
                            text: "Pick a folder containing base.png, keys.png, idmap.png, glow.png, and normal.png — or assign individual files below."
                        }

                        Repeater {
                            model: [
                                { key: "base",   label: "base.png",   desc: "Clean unlit cutout (RGBA)",        req: true,  path: lab.pathBase },
                                { key: "keys",   label: "keys.png",   desc: "Isolated keycaps only (RGBA)",     req: true,  path: lab.pathKeys },
                                { key: "idmap",  label: "idmap.png",  desc: "Flat distinct colour per key",     req: true,  path: lab.pathIdmap },
                                { key: "glow",   label: "glow.png",   desc: "White emissive light pass",        req: true,  path: lab.pathGlow },
                                { key: "normal", label: "normal.png", desc: "OpenGL tangent-space normals",     req: true,  path: lab.pathNormal },
                                { key: "mask",   label: "mask.png",   desc: "Optional B&W switch gap mask",     req: false, path: lab.pathMask }
                            ]
                            delegate: Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: 56
                                radius: 8
                                color: Qt.rgba(lab.colText.r, lab.colText.g, lab.colText.b, 0.04)
                                border.color: modelData.path ? "#34c759" : lab.colBorderSoft
                                border.width: 1

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.margins: 8
                                    spacing: 10

                                    // Thumbnail preview
                                    Rectangle {
                                        width: 56; height: 36; radius: 5
                                        color: Qt.rgba(0, 0, 0, 0.28)
                                        border.color: lab.colBorderSoft
                                        clip: true
                                        Image {
                                            anchors.fill: parent
                                            anchors.margins: 2
                                            fillMode: Image.PreserveAspectFit
                                            source: modelData.path ? ("file://" + modelData.path) : ""
                                            asynchronous: true
                                        }
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2
                                        RowLayout {
                                            spacing: 6
                                            Label {
                                                text: modelData.label
                                                font.bold: true
                                                font.family: "monospace"
                                                font.pixelSize: 12
                                            }
                                            Label {
                                                text: modelData.req ? "required" : "optional"
                                                font.pixelSize: 10
                                                color: modelData.path ? "#34c759" : lab.colMuted
                                            }
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            text: modelData.path ? modelData.path : modelData.desc
                                            color: lab.colMuted
                                            font.pixelSize: 11
                                            elide: Text.ElideMiddle
                                        }
                                    }

                                    Button {
                                        icon.name: "document-open"
                                        text: "Browse…"
                                        onClicked: {
                                            lab.activeLayerTarget = modelData.key;
                                            layerFileDialog.open();
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // ====================================================== Step 3: Compile, Preview & PR
                ScrollView {
                    id: step3Scroll
                    clip: true
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                    ColumnLayout {
                        width: step3Scroll.availableWidth
                        spacing: 12

                        RowLayout {
                            Layout.fillWidth: true
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: "Compile & Install Preset"
                                    font.pixelSize: 15; font.bold: true
                                }
                                Label {
                                    text: lab.computedId
                                        ? ("Target: " + bridge.keyboardsDir() + "/" + lab.computedId)
                                        : "Set a valid USB VID and PID in Step 1 first."
                                    color: lab.colMuted
                                    font.pixelSize: 11
                                    elide: Text.ElideMiddle
                                    Layout.fillWidth: true
                                }
                            }
                            Button {
                                highlighted: true
                                icon.name: "system-run"
                                enabled: !lab.building && lab.computedId.length > 0 && lab.requiredLayersReady
                                text: lab.building ? "Compiling…" : "Compile & Install"
                                onClicked: lab.startCompile()
                            }
                        }

                        // Build log box
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 136
                            radius: 8
                            color: Qt.rgba(0, 0, 0, 0.25)
                            border.color: lab.colBorderSoft
                            clip: true

                            ScrollView {
                                id: logScroll
                                anchors.fill: parent
                                anchors.margins: 8
                                clip: true
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                                TextEdit {
                                    width: logScroll.availableWidth
                                    readOnly: true
                                    selectByMouse: true
                                    wrapMode: TextEdit.Wrap
                                    color: lab.colText
                                    font.family: "monospace"
                                    font.pixelSize: 11
                                    text: lab.buildLog.length > 0
                                        ? lab.buildLog
                                        : "Ready. Click \"Compile & Install\" to run build_art.py and generate art_base, art_slot, art_glow, art_normal, and keyrects.json."
                                }
                            }
                        }

                        // Compiled preview thumbnails
                        ColumnLayout {
                            Layout.fillWidth: true
                            visible: lab.buildOk && lab.builtPresetDir.length > 0
                            spacing: 8

                            Label { text: "Compiled Shader Textures"; font.bold: true; font.pixelSize: 13 }

                            GridLayout {
                                Layout.fillWidth: true
                                columns: 4
                                columnSpacing: 8
                                rowSpacing: 6

                                Repeater {
                                    model: [
                                        { file: "art_base.png",   title: "Base" },
                                        { file: "art_slot.png",   title: "Slot IDs" },
                                        { file: "art_glow.png",   title: "Glow RGB" },
                                        { file: "art_normal.png", title: "Normals" }
                                    ]
                                    delegate: ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        Rectangle {
                                            Layout.fillWidth: true
                                            implicitHeight: 62
                                            radius: 6
                                            color: Qt.rgba(0, 0, 0, 0.35)
                                            border.color: lab.colBorderSoft
                                            clip: true
                                            Image {
                                                anchors.fill: parent
                                                anchors.margins: 3
                                                fillMode: Image.PreserveAspectFit
                                                cache: false
                                                source: lab.builtPresetDir
                                                    ? ("file://" + lab.builtPresetDir + "/" + modelData.file + "?v=" + lab.previewBust)
                                                    : ""
                                            }
                                        }
                                        Label {
                                            Layout.alignment: Qt.AlignHCenter
                                            text: modelData.title
                                            font.pixelSize: 11
                                            color: lab.colMuted
                                        }
                                    }
                                }
                            }
                        }

                        Rectangle { Layout.fillWidth: true; height: 1; color: lab.colBorderSoft }

                        // Test & Contribute (PR) shortcuts
                        Label { text: "Test & Contribute"; font.bold: true; font.pixelSize: 13 }

                        Flow {
                            Layout.fillWidth: true
                            spacing: 8

                            Button {
                                highlighted: lab.buildOk
                                icon.name: "view-preview"
                                enabled: lab.buildOk && lab.builtDeviceId.length > 0
                                text: "Preview on stage"
                                onClicked: {
                                    lab.previewPresetRequested(lab.builtDeviceId);
                                    lab.close();
                                }
                            }
                            Button {
                                icon.name: "folder-open"
                                enabled: lab.builtPresetDir.length > 0
                                text: "Open preset folder"
                                onClicked: bridge.openPath(lab.builtPresetDir)
                            }
                            Button {
                                icon.name: "document-export"
                                enabled: lab.buildOk
                                text: "Export clean PR bundle…"
                                onClicked: exportPrDialog.open()
                            }
                            Button {
                                icon.name: "edit-copy"
                                enabled: lab.computedId.length > 0
                                text: "Copy PR description"
                                onClicked: lab.copyPrTemplate()
                            }
                        }
                    }
                }
            }

            // Step navigation bar
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Button {
                    icon.name: "go-previous"
                    text: "Back"
                    enabled: lab.stepIndex > 0
                    onClicked: lab.stepIndex--
                }
                Item { Layout.fillWidth: true }
                Button {
                    icon.name: "go-next"
                    text: "Next"
                    visible: lab.stepIndex < 3
                    highlighted: true
                    onClicked: lab.stepIndex++
                }
            }
        }
    }
}
