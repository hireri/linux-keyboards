import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

Dialog {
    id: lab
    title: "Preset Lab"
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent ? parent.width - 48 : 820, 840)
    height: Math.min(parent ? parent.height - 48 : 590, 600)
    leftPadding: 20; rightPadding: 20; topPadding: 8; bottomPadding: 16
    standardButtons: Dialog.Close
    header: Label { text: lab.title; font.bold: true; font.pixelSize: 15; leftPadding: 20; rightPadding: 20; topPadding: 16; bottomPadding: 6 }

    // Theme colours passed from Main.qml
    property color colText: palette.windowText
    property color colBase: palette.base
    property color colBorder: Qt.rgba(colText.r, colText.g, colText.b, 0.14)
    property color colMuted: Qt.rgba(colText.r, colText.g, colText.b, 0.56)
    property color colBorderSoft: Qt.rgba(colText.r, colText.g, colText.b, 0.08)
    property color colAccent: palette.highlight
    property int uiRadius: 8
    readonly property color colSuccess: "#34c759"

    signal toastRequested(string message, bool isError)
    signal previewPresetRequested(string deviceId)

    // Wizard state (0 = Library, 1 = Identity, 2 = Prompt, 3 = Layers, 4 = Compile)
    property int stepIndex: 0
    property var hidDevices: []
    property var presetsList: []
    property var driversList: []

    // Step 1: Identity & Specs
    property string kbName: ""
    property string vendorId: ""
    property string productId: ""
    property string backendKind: "via"
    property int keyRows: 5
    property int targetWidth: 1596
    property string viaJsonPath: ""
    property bool specsExpanded: false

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
    property bool nbCustomLighting: false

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
    readonly property string ledOrientationKey: nbLedIndex === 0 ? "south" : nbLedIndex === 1 ? "north" : "center"

    // Step 3: Source layer paths (keys & mask removed from UI; glow & normal are optional)
    property string pathBase: ""
    property string pathIdmap: ""
    property string pathGlow: ""
    property string pathNormal: ""

    // Step 4: Build state
    property bool building: false
    property bool buildOk: false
    property string builtDeviceId: ""
    property string builtPresetDir: ""
    property string buildLog: ""
    property int previewBust: 0
    property bool exportIncludeSource: false

    // Backend identifier <-> picker order (index 0 is the default for unknown values)
    readonly property var backendKinds: ["via", "bytetech_he", "galaxy70"]
    readonly property var backendLabels: [
        "QMK / VIA (standard via.json)", "ByteTech / AULA Hall-Effect (bytetech_he)",
        "Galaxy 70 (Sonix RGB)"
    ]

    function normaliseUsbIdPart(raw) {
        let value = (raw || "").trim().toLowerCase();
        if (value.indexOf("0x") === 0) value = value.slice(2);
        if (!/^[0-9a-f]{1,4}$/.test(value)) return "";
        while (value.length < 4) value = "0" + value;
        return value;
    }
    readonly property string computedId: {
        const vendor = normaliseUsbIdPart(vendorId);
        const product = normaliseUsbIdPart(productId);
        return (vendor && product) ? (vendor + "_" + product) : "";
    }

    readonly property bool requiredLayersReady:
        pathBase.length > 0 && pathIdmap.length > 0

    function refreshInstalledPresets() {
        previewBust++;
        presetsList = bridge.installedPresets();
        driversList = bridge.installedDrivers();
    }
    function appendBuildLog(line) {
        buildLog += (buildLog.length > 0 ? "\n" : "") + line;
    }
    function openLab() {
        hidDevices = bridge.detectedHidDevices();
        refreshInstalledPresets();
        stepIndex = 0;
        open();
    }

    function resetForNewPreset() {
        kbName = "";
        vendorId = "";
        productId = "";
        backendKind = "via";
        keyRows = 5;
        viaJsonPath = "";
        specLayout = ""; specConnectivity = ""; specBattery = "";
        specCase = ""; specMounting = ""; specSwitches = ""; specPolling = "";
        nbLedIndex = 0; nbKeycapIndex = 0; nbPlateIndex = 0; nbCaseIndex = 0;
        nbExtra = "none"; nbCustomLighting = false;
        pathBase = ""; pathIdmap = ""; pathGlow = ""; pathNormal = "";
        buildOk = false; buildLog = ""; builtDeviceId = ""; builtPresetDir = "";
        if (bridge.hasDevice && !bridge.isOfflinePreview) prefillFromActiveDevice();
        stepIndex = 1;
    }

    function loadPresetForEditing(preset) {
        if (!preset) return;
        kbName = preset.name || preset.id || "";
        vendorId = preset.vendorId || "";
        productId = preset.productId || "";
        backendKind = preset.backend || "via";
        keyRows = preset.rows || 5;
        viaJsonPath = preset.viaJson || "";
        const orientation = (preset.ledOrientation || "south").toLowerCase();
        nbLedIndex = (orientation === "north") ? 1 : (orientation === "center" ? 2 : 0);

        const specs = preset.specs || {};
        specLayout = specs.layout || "";
        specConnectivity = specs.connectivity || "";
        specBattery = specs.battery || "";
        specCase = specs.caseMaterial || "";
        specMounting = specs.mounting || "";
        specSwitches = specs.switches || "";
        specPolling = specs.pollingRate || "";

        const source = preset.source || {};
        pathBase = source.base || "";
        pathIdmap = source.idmap || "";
        pathGlow = source.glow || "";
        pathNormal = source.normal || "";
        nbCustomLighting = (pathGlow.length > 0 || pathNormal.length > 0);

        builtDeviceId = preset.id || "";
        builtPresetDir = preset.dir || "";
        buildOk = !!(preset.baseImage || preset.dir);
        buildLog = "";
        stepIndex = 1;
        toastRequested("Loaded " + kbName + " for editing", false);
    }

    function prefillFromActiveDevice() {
        if (!bridge.hasDevice) return;
        kbName = bridge.deviceName;
        const idParts = bridge.deviceId.split("_");
        if (idParts.length === 2) {
            vendorId = "0x" + idParts[0];
            productId = "0x" + idParts[1];
        }
        backendKind = bridge.backendKind || "via";
        // Epomaker Galaxy 70 (05ac:024f) has 6 physical rows; other layouts default to 5.
        keyRows = (bridge.deviceId === "05ac_024f") ? 6 : 5;
        toastRequested("Filled from " + bridge.deviceName, false);
    }

    function applyViaJson(path) {
        viaJsonPath = path;
        const info = bridge.parseViaJson(path);
        if (!info || !info.valid) {
            toastRequested("Could not parse via.json", true);
            return;
        }
        backendKind = "via";
        if (info.name) kbName = info.name;
        if (info.vendorId) vendorId = info.vendorId;
        if (info.productId) productId = info.productId;
        if (info.rows) keyRows = info.rows;
        if (info.layoutHint) specLayout = info.layoutHint;
        if (info.hasEncoder && (nbExtra === "none" || nbExtra.trim().length === 0)) {
            nbExtra = "rotary knob (unlit)";
        }
        toastRequested("Imported via.json" + (info.name ? (" (" + info.name + ")") : ""), false);
    }

    function applyScannedFolder(folderUrl) {
        const found = bridge.scanSourceFolder(folderUrl);
        let count = 0;
        if (found.base) { pathBase = found.base; count++; }
        if (found.idmap) { pathIdmap = found.idmap; count++; }
        if (found.glow) { pathGlow = found.glow; count++; }
        if (found.normal) { pathNormal = found.normal; count++; }
        if (found.viaJson) { applyViaJson(found.viaJson); count++; }
        if (found.manifest) {
            const manifest = found.manifest;
            if (manifest.name && !kbName) kbName = manifest.name;
            if (manifest.vendorId && !vendorId) vendorId = manifest.vendorId;
            if (manifest.productId && !productId) productId = manifest.productId;
            if (manifest.backend) backendKind = manifest.backend;
            if (manifest.rows) keyRows = manifest.rows;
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

    function buildFullPrompt() {
        let itemNumber = 3;
        let optionalLines = "";
        if (nbCustomLighting) {
            optionalLines += "\n" + itemNumber + ". `glow.png` (Transparent PNG / RGBA): ONLY the pure white (#FFFFFF) RGB lighting pass with varying alpha, strictly following the KEYBOARD HARDWARE SPEC above. Imagine every key's LED is set to full-brightness white: bias each key's hotspot toward the specified LED orientation (bottom edge for south-facing, top edge for north-facing), show soft white light peeking out of switch gaps and reflecting off the plate/lower skirts/inner case walls, and match the specified keycap type (opaque tops stay fully transparent; shine-through lights only legends; pudding/clear lights skirts or bodies). Keep outer background and unlit hardware transparent; no colour tint, no keyboard texture, no dark shadows.";
            itemNumber++;
            optionalLines += "\n" + itemNumber + ". `normal.png` (Opaque PNG): Clean OpenGL tangent-space normal map (+X right in Red, +Y up in Green, +Z toward camera in Blue). Flat case surfaces, gaps, and flat keycap tops must be neutral flat blue (128, 128, 255); all four sloped keycap bevels, concave dishes, and recessed inner case walls must encode smooth outward-tilting normals. No diffuse colour, lighting, shadows, grain, or legends.";
        }
        const outputCount = 2 + (nbCustomLighting ? 2 : 0);
        return buildSpecBlock() + "\n\n"
             + "From the attached top-down keyboard product photo, generate " + outputCount + " separate, pixel-for-pixel aligned PNG images at the exact same resolution, framing, and keycap positions (do not crop, resize, rotate, or shift any key between outputs):\n\n"
             + "1. `base.png` (Transparent PNG / RGBA): Clean cutout of the unlit keyboard chassis, keycaps, and knobs/badges on true transparency. Remove all desk background, drop shadows, and outer glow. Do not alter any keycap, legend, or colour.\n"
             + "2. `idmap.png` (Flat PNG): Unshaded per-key ID map. Make the background, case, knobs/badges, and all gaps pure white (#FFFFFF) or transparent. Fill each keycap's full silhouette with one solid, flat, saturated colour using a distinct hue from all adjacent keys (no gradients, shading, outlines, halos, or legends)."
             + optionalLines;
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
            ledOrientation: lab.ledOrientationKey,
            viaJson: viaJsonPath,
            base: pathBase,
            idmap: pathIdmap,
            glow: pathGlow,
            normal: pathNormal,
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
        const deviceId = builtDeviceId || computedId || "<vid>_<pid>";
        const keyboardName = kbName.trim() || deviceId;
        const hasArt = (pathBase.length > 0 && pathIdmap.length > 0) || buildOk;
        const hasLayout = viaJsonPath.length > 0 || backendKind === "bytetech_he";
        const prText = "## Keyboard Preset Submission\n\n"
                 + "- Keyboard name: " + keyboardName + "\n"
                 + "- USB VID:PID (`<vid>_<pid>`): `" + deviceId + "`\n"
                 + "- Backend (`via` | `bytetech_he` | `galaxy70`): `" + backendKind + "`\n"
                 + "- Art pack (`art_*.png` + `keyrects.json`): " + (hasArt ? "Yes" : "No") + "\n"
                 + "- Layout (`layout.json` or `via.json`): " + (hasLayout ? "Yes" : "No") + "\n\n"
                 + "## Checklist\n"
                 + "- [x] Folder is lowercase `<vid>_<pid>` under `keyboards/`\n"
                 + "- [x] Entry added to `index.json`\n"
                 + "- [x] `manifest.json` includes `id`, `name`, `vendorId`, `productId`, `backend`\n"
                 + "- [x] Tested locally with `./install.sh " + deviceId + "` or Preset Lab preview\n"
                 + "- [ ] `python3 tools/validate_presets.py` passes\n\n"
                 + "## Screenshot\n"
                 + "<!-- Optional: screenshot of the keyboard rendered in Linux Keyboards. -->\n";
        bridge.copyToClipboard(prText);
        toastRequested("PR description copied to clipboard", false);
    }

    Connections {
        target: bridge
        function onPresetBuildLog(line) {
            lab.appendBuildLog(line);
        }
        function onPresetBuildFinished(ok, devId, dir, msg) {
            lab.building = false;
            lab.buildOk = ok;
            lab.builtDeviceId = devId;
            lab.builtPresetDir = dir;
            if (ok) lab.refreshInstalledPresets();
            lab.appendBuildLog((ok ? "✓ " : "✗ ") + msg);
            lab.toastRequested(msg, !ok);
        }
        function onPresetsFolderChanged() {
            lab.refreshInstalledPresets();
        }
        function onJobDone(operation, succeeded, message) {
            if (operation === "fetch_online" || operation === "install_driver") {
                lab.refreshInstalledPresets();
            }
        }
    }

    // File / folder pickers
    property string activeLayerTarget: ""
    FileDialog {
        id: layerFileDialog
        title: "Select image layer"
        nameFilters: ["Images (*.png *.jpg *.jpeg)", "All files (*)"]
        onAccepted: {
            const localPath = bridge.urlToLocalPath(selectedFile.toString());
            if (lab.activeLayerTarget === "base") lab.pathBase = localPath;
            else if (lab.activeLayerTarget === "idmap") lab.pathIdmap = localPath;
            else if (lab.activeLayerTarget === "glow") lab.pathGlow = localPath;
            else if (lab.activeLayerTarget === "normal") lab.pathNormal = localPath;
        }
    }
    FileDialog {
        id: viaFileDialog
        title: "Select VIA layout JSON (via.json)"
        nameFilters: ["JSON files (*.json)", "All files (*)"]
        onAccepted: lab.applyViaJson(bridge.urlToLocalPath(selectedFile.toString()))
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
            const outputDir = bridge.exportPresetForPr(lab.builtDeviceId || lab.computedId, selectedFolder.toString(), lab.exportIncludeSource);
            if (outputDir.length > 0) {
                lab.toastRequested("Exported PR bundle to " + outputDir, false);
                bridge.openPath(outputDir);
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
                    { title: "Presets", icon: "view-list-icons" },
                    { title: "1. Identity", icon: "input-keyboard" },
                    { title: "2. Prompt Builder", icon: "document-edit" },
                    { title: "3. Source Layers", icon: "folder-pictures" },
                    { title: "4. Compile & PR", icon: "system-run" }
                ]
                delegate: ItemDelegate {
                    Layout.fillWidth: true
                    text: modelData.title
                    icon.name: modelData.icon
                    icon.color: "transparent"
                    icon.width: 18; icon.height: 18
                    highlighted: lab.stepIndex === index
                    Accessible.name: modelData.title
                    onClicked: {
                        if (index === 0) lab.refreshInstalledPresets();
                        lab.stepIndex = index;
                    }
                }
            }

            Item { Layout.fillHeight: true }

            Rectangle { Layout.fillWidth: true; height: 1; color: lab.colBorderSoft }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.topMargin: 6
                spacing: 3
                Label {
                    text: lab.computedId ? ("ID: " + lab.computedId) : "ID: not set"
                    font.family: "monospace"
                    font.pixelSize: 11
                    color: lab.colMuted
                }
                Label {
                    readonly property int count: (lab.pathBase ? 1 : 0) + (lab.pathIdmap ? 1 : 0)
                    text: "Layers: " + count + "/2 required"
                    font.pixelSize: 11
                    color: count === 2 ? lab.colSuccess : lab.colMuted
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

                // ====================================================== Page 0: Installed Presets Library
                ScrollView {
                    id: libraryScroll
                    clip: true
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                    ColumnLayout {
                        width: libraryScroll.availableWidth
                        spacing: 12

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            Label {
                                text: "Installed Presets"
                                font.pixelSize: 15; font.bold: true
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                            }

                            LabIconButton {
                                icon.name: "view-refresh"
                                enabled: !bridge.busy
                                ToolTip.visible: hovered
                                ToolTip.text: "Refresh installed presets"
                                Accessible.name: "Refresh installed presets"
                                onClicked: {
                                    lab.refreshInstalledPresets();
                                    bridge.reloadPresets();
                                    lab.toastRequested("Presets refreshed", false);
                                }
                            }

                            LabIconButton {
                                icon.name: "folder-open"
                                icon.color: "transparent"
                                ToolTip.visible: hovered
                                ToolTip.text: "Open presets folder"
                                Accessible.name: "Open presets folder"
                                onClicked: bridge.openPresetsFolder()
                            }

                            Button {
                                icon.name: "download"
                                enabled: !bridge.busy
                                text: "Fetch online"
                                ToolTip.visible: hovered
                                ToolTip.text: "Download presets, VIA definitions, and driver metadata for plugged-in keyboards"
                                onClicked: bridge.fetchOnlineDefinitions(true)
                            }

                            Button {
                                highlighted: true
                                icon.name: "list-add"
                                text: "New preset"
                                onClicked: lab.resetForNewPreset()
                            }
                        }

                        // Standard progress feedback while fetching online definitions
                        ColumnLayout {
                            Layout.fillWidth: true
                            visible: bridge.busy && !bridge.driverInstalling
                            spacing: 4

                            ProgressBar {
                                Layout.fillWidth: true
                                indeterminate: bridge.busyProgress < 0
                                from: 0
                                to: 1
                                value: bridge.busyProgress >= 0 ? bridge.busyProgress : 0
                            }

                            Label {
                                Layout.fillWidth: true
                                font.pixelSize: 12
                                color: lab.colMuted
                                elide: Text.ElideRight
                                text: bridge.busyMessage.length > 0 ? bridge.busyMessage : "Working…"
                            }
                        }

                        // Empty state when no presets installed yet
                        Rectangle {
                            visible: lab.presetsList.length === 0
                            Layout.fillWidth: true
                            implicitHeight: emptyPresetsCol.implicitHeight + 40
                            radius: Math.min(8, lab.uiRadius)
                            color: lab.colBase
                            border.color: lab.colBorder
                            border.width: 1

                            ColumnLayout {
                                id: emptyPresetsCol
                                anchors.centerIn: parent
                                width: Math.min(parent.width - 40, 380)
                                spacing: 8

                                Label {
                                    Layout.alignment: Qt.AlignHCenter
                                    text: "No presets installed yet"
                                    font.bold: true
                                    font.pixelSize: 14
                                }
                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    wrapMode: Text.WordWrap
                                    font.pixelSize: 12
                                    color: lab.colMuted
                                    text: "Download presets for plugged-in keyboards from linux-keyboard-presets, or create a custom art pack."
                                }
                                Row {
                                    Layout.alignment: Qt.AlignHCenter
                                    Layout.topMargin: 6
                                    spacing: 8
                                    Button {
                                        highlighted: true
                                        icon.name: "list-add"
                                        text: "New preset"
                                        onClicked: lab.resetForNewPreset()
                                    }
                                    Button {
                                        icon.name: "download"
                                        enabled: !bridge.busy
                                        text: "Fetch online"
                                        onClicked: bridge.fetchOnlineDefinitions(true)
                                    }
                                }
                            }
                        }

                        // Installed presets list container
                        Rectangle {
                            visible: lab.presetsList.length > 0
                            Layout.fillWidth: true
                            implicitHeight: presetsListCol.implicitHeight
                            radius: Math.min(8, lab.uiRadius)
                            color: lab.colBase
                            border.color: lab.colBorder
                            border.width: 1
                            clip: true

                            ColumnLayout {
                                id: presetsListCol
                                anchors.left: parent.left
                                anchors.right: parent.right
                                spacing: 0

                                Repeater {
                                    model: lab.presetsList
                                    delegate: ColumnLayout {
                                        id: presetRow
                                        readonly property bool isDeletable: !!modelData.isLocalOverride || !!modelData.isCachedOnline
                                        readonly property string sourceLabel: modelData.isCachedOnline ? "downloaded" : "local"
                                        Layout.fillWidth: true
                                        spacing: 0

                                        RowLayout {
                                            Layout.fillWidth: true
                                            Layout.leftMargin: 12
                                            Layout.rightMargin: 10
                                            Layout.topMargin: 10
                                            Layout.bottomMargin: 10
                                            spacing: 12

                                            Rectangle {
                                                width: 108; height: 46; radius: 5
                                                color: Qt.rgba(0, 0, 0, 0.28)
                                                border.color: lab.colBorderSoft
                                                clip: true
                                                Image {
                                                    anchors.fill: parent
                                                    anchors.margins: 3
                                                    fillMode: Image.PreserveAspectFit
                                                    cache: false
                                                    asynchronous: true
                                                    source: modelData.baseImage
                                                        ? ("file://" + modelData.baseImage + "?v=" + lab.previewBust)
                                                        : ""
                                                }
                                            }

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 3
                                                Label {
                                                    text: modelData.name
                                                    font.bold: true
                                                    font.pixelSize: 13
                                                    Layout.fillWidth: true
                                                    elide: Text.ElideRight
                                                }
                                                Label {
                                                    text: modelData.id + "  ·  " + modelData.backend
                                                        + (modelData.keys > 0 ? ("  ·  " + modelData.keys + " keys") : "")
                                                        + "  ·  " + presetRow.sourceLabel
                                                    font.family: "monospace"
                                                    font.pixelSize: 11
                                                    color: lab.colMuted
                                                    Layout.fillWidth: true
                                                    elide: Text.ElideRight
                                                }
                                            }

                                            Button {
                                                text: "Preview"
                                                Accessible.name: "Preview " + modelData.name
                                                onClicked: {
                                                    lab.previewPresetRequested(modelData.id);
                                                    lab.close();
                                                }
                                            }

                                            Button {
                                                text: "Edit"
                                                Accessible.name: "Edit " + modelData.name
                                                onClicked: lab.loadPresetForEditing(modelData)
                                            }

                                            LabIconButton {
                                                icon.name: "folder-open"
                                                icon.color: "transparent"
                                                ToolTip.visible: hovered
                                                ToolTip.text: "Open this preset's folder"
                                                onClicked: bridge.openPath(modelData.dir)
                                            }

                                            LabIconButton {
                                                visible: presetRow.isDeletable
                                                icon.name: "edit-delete"
                                                ToolTip.visible: hovered
                                                ToolTip.text: "Delete preset"
                                                onClicked: {
                                                    const presetId = modelData.id;
                                                    const presetName = modelData.name;
                                                    Qt.callLater(function() {
                                                        if (bridge.removeLocalPresetOverride(presetId)) {
                                                            lab.toastRequested("Removed preset " + presetName, false);
                                                        }
                                                    });
                                                }
                                            }
                                        }

                                        Rectangle {
                                            Layout.fillWidth: true
                                            height: 1
                                            color: lab.colBorderSoft
                                            visible: index < lab.presetsList.length - 1
                                        }
                                    }
                                }
                            }
                        }

                        // Installed external drivers
                        RowLayout {
                            visible: lab.driversList.length > 0
                            Layout.fillWidth: true
                            Layout.topMargin: 6
                            spacing: 6

                            Label {
                                text: "Installed Drivers"
                                font.pixelSize: 14; font.bold: true
                                Layout.fillWidth: true
                            }
                            LabIconButton {
                                icon.name: "folder-open"
                                icon.color: "transparent"
                                ToolTip.visible: hovered
                                ToolTip.text: "Open drivers folder"
                                Accessible.name: "Open drivers folder"
                                onClicked: bridge.openDriversFolder()
                            }
                        }

                        Rectangle {
                            visible: lab.driversList.length > 0
                            Layout.fillWidth: true
                            implicitHeight: driversListCol.implicitHeight
                            radius: Math.min(8, lab.uiRadius)
                            color: lab.colBase
                            border.color: lab.colBorder
                            border.width: 1
                            clip: true

                            ColumnLayout {
                                id: driversListCol
                                anchors.left: parent.left
                                anchors.right: parent.right
                                spacing: 0

                                Repeater {
                                    model: lab.driversList
                                    delegate: ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 0

                                        RowLayout {
                                            Layout.fillWidth: true
                                            Layout.leftMargin: 12
                                            Layout.rightMargin: 10
                                            Layout.topMargin: 8
                                            Layout.bottomMargin: 8
                                            spacing: 10

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 2
                                                Label {
                                                    text: "lk-driver-" + modelData.backend + "  (" + Math.max(1, Math.round(modelData.sizeBytes / 1024)) + " KB)"
                                                    font.bold: true
                                                    font.pixelSize: 13
                                                }
                                                Label {
                                                    text: modelData.sha256 ? ("SHA-256: " + modelData.sha256.slice(0, 16) + "…") : modelData.path
                                                    font.family: "monospace"
                                                    font.pixelSize: 11
                                                    color: lab.colMuted
                                                    elide: Text.ElideMiddle
                                                    Layout.fillWidth: true
                                                }
                                            }

                                            LabIconButton {
                                                icon.name: "edit-delete"
                                                ToolTip.visible: hovered
                                                ToolTip.text: "Delete driver binary and clear approval"
                                                onClicked: {
                                                    const drvBackend = modelData.backend;
                                                    Qt.callLater(function() {
                                                        if (bridge.removeDriver(drvBackend)) {
                                                            lab.toastRequested("Removed driver " + drvBackend, false);
                                                        }
                                                    });
                                                }
                                            }
                                        }

                                        Rectangle {
                                            Layout.fillWidth: true
                                            height: 1
                                            color: lab.colBorderSoft
                                            visible: index < lab.driversList.length - 1
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // ====================================================== Page 1: Identity & Specs
                ScrollView {
                    id: step0Scroll
                    clip: true
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                    ColumnLayout {
                        width: step0Scroll.availableWidth
                        spacing: 14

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
                                icon.color: "transparent"
                                text: "Use connected board"
                                onClicked: lab.prefillFromActiveDevice()
                            }
                        }

                        // 1. Backend first
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12
                            Label { text: "Backend"; color: lab.colMuted; Layout.preferredWidth: 100 }
                            ComboBox {
                                Layout.fillWidth: true
                                model: lab.backendLabels
                                currentIndex: Math.max(0, lab.backendKinds.indexOf(lab.backendKind))
                                onActivated: (backendIndex) => {
                                    lab.backendKind = lab.backendKinds[backendIndex];
                                }
                            }
                        }

                        // 2. Quick-fill from via.json (when VIA backend is chosen)
                        RowLayout {
                            Layout.fillWidth: true
                            visible: lab.backendKind === "via"
                            spacing: 12
                            Label { text: "VIA layout"; color: lab.colMuted; Layout.preferredWidth: 100 }
                            Label {
                                Layout.fillWidth: true
                                text: lab.viaJsonPath ? lab.viaJsonPath : "Not loaded"
                                color: lab.viaJsonPath ? lab.colText : lab.colMuted
                                elide: Text.ElideMiddle
                            }
                            Button {
                                highlighted: !lab.viaJsonPath
                                icon.name: "document-open"
                                icon.color: "transparent"
                                text: lab.viaJsonPath ? "Change…" : "Import via.json…"
                                onClicked: viaFileDialog.open()
                            }
                        }

                        // Quick pick from detected HID devices
                        RowLayout {
                            Layout.fillWidth: true
                            visible: lab.hidDevices.length > 0
                            spacing: 12
                            Label { text: "Detected USB"; color: lab.colMuted; Layout.preferredWidth: 100 }
                            ComboBox {
                                Layout.fillWidth: true
                                model: {
                                    const labels = ["Pick a plugged-in USB keyboard…"];
                                    for (let deviceIndex = 0; deviceIndex < lab.hidDevices.length; deviceIndex++) {
                                        const device = lab.hidDevices[deviceIndex];
                                        labels.push(device.name + " (" + device.vidPid + ")");
                                    }
                                    return labels;
                                }
                                onActivated: (deviceIndex) => {
                                    if (deviceIndex <= 0) return;
                                    const device = lab.hidDevices[deviceIndex - 1];
                                    lab.kbName = device.name;
                                    const vidPidParts = device.vidPid.split(":");
                                    if (vidPidParts.length === 2) {
                                        lab.vendorId = "0x" + vidPidParts[0];
                                        lab.productId = "0x" + vidPidParts[1];
                                    }
                                    lab.backendKind = (vidPidParts.length === 2 && vidPidParts[0].toLowerCase() === "372e")
                                        ? "bytetech_he"
                                        : (device.usage.indexOf("0xFF60") >= 0 ? "via" : "galaxy70");
                                }
                            }
                        }

                        Rectangle { Layout.fillWidth: true; height: 1; color: lab.colBorderSoft }

                        // 3. Core identity fields
                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 12
                            rowSpacing: 10

                            Label { text: "Keyboard name"; color: lab.colMuted; Layout.preferredWidth: 100 }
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

                            Label { text: "Key rows"; color: lab.colMuted }
                            SpinBox {
                                from: 1; to: 10
                                value: lab.keyRows
                                onValueModified: lab.keyRows = value
                            }
                        }

                        Rectangle { Layout.fillWidth: true; height: 1; color: lab.colBorderSoft }

                        // 4. Collapsible Optional Technical Specs
                        RowLayout {
                            Layout.fillWidth: true
                            ToolButton {
                                icon.name: lab.specsExpanded ? "arrow-down" : "arrow-right"
                                text: "Technical Specs (optional)"
                                display: AbstractButton.TextBesideIcon
                                onClicked: lab.specsExpanded = !lab.specsExpanded
                            }
                            Item { Layout.fillWidth: true }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            visible: lab.specsExpanded
                            columns: 2
                            columnSpacing: 12
                            rowSpacing: 8

                            Label { text: "Layout"; color: lab.colMuted; Layout.preferredWidth: 100 }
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
                            text: "Prompt Builder"
                            font.pixelSize: 15; font.bold: true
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
                                onActivated: (i) => {
                                    lab.nbKeycapIndex = i;
                                    if (i > 0) lab.nbCustomLighting = true;
                                }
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

                        CheckBox {
                            Layout.fillWidth: true
                            text: "Also generate custom glow.png & normal.png (for shine-through / clear caps)"
                            checked: lab.nbCustomLighting
                            onToggled: lab.nbCustomLighting = checked
                        }

                        Rectangle { Layout.fillWidth: true; height: 1; color: lab.colBorderSoft }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Label {
                                text: "Prompt Preview"
                                font.pixelSize: 13; font.bold: true
                                Layout.fillWidth: true
                            }
                            Button {
                                icon.name: "edit-copy"
                                text: "Copy prompt"
                                onClicked: {
                                    bridge.copyToClipboard(lab.buildFullPrompt());
                                    lab.toastRequested("Prompt copied to clipboard", false);
                                }
                            }
                        }

                        TextPanel {
                            text: lab.buildFullPrompt()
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
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: "Source Layers"
                                    font.pixelSize: 15; font.bold: true
                                }
                                Label {
                                    text: "Only base.png and idmap.png are required — glow and normal maps are auto-generated."
                                    font.pixelSize: 12
                                    color: lab.colMuted
                                    wrapMode: Text.WordWrap
                                    Layout.fillWidth: true
                                }
                            }
                            Button {
                                icon.name: "folder-open"
                                icon.color: "transparent"
                                text: "Auto-fill folder…"
                                onClicked: sourceFolderDialog.open()
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: layersListCol.implicitHeight
                            radius: Math.min(8, lab.uiRadius)
                            color: lab.colBase
                            border.color: lab.colBorder
                            border.width: 1
                            clip: true

                            ColumnLayout {
                                id: layersListCol
                                anchors.left: parent.left
                                anchors.right: parent.right
                                spacing: 0

                                Repeater {
                                    model: [
                                        { key: "base",   label: "base.png",   desc: "Unlit cutout (RGBA)",        req: true,  path: lab.pathBase },
                                        { key: "idmap",  label: "idmap.png",  desc: "Flat colour per key",        req: true,  path: lab.pathIdmap },
                                        { key: "glow",   label: "glow.png",   desc: "White emissive light pass",  req: false, path: lab.pathGlow },
                                        { key: "normal", label: "normal.png", desc: "Tangent-space normals",      req: false, path: lab.pathNormal }
                                    ]
                                    delegate: ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 0

                                        RowLayout {
                                            Layout.fillWidth: true
                                            Layout.leftMargin: 12
                                            Layout.rightMargin: 10
                                            Layout.topMargin: 8
                                            Layout.bottomMargin: 8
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
                                                        text: modelData.path ? "loaded" : (modelData.req ? "required" : "optional")
                                                        font.pixelSize: 11
                                                        color: modelData.path ? lab.colSuccess : lab.colMuted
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

                                            LabIconButton {
                                                visible: !modelData.req && modelData.path.length > 0
                                                icon.name: "edit-clear"
                                                icon.color: "transparent"
                                                ToolTip.visible: hovered
                                                ToolTip.text: "Clear optional layer (use auto-generated)"
                                                Accessible.name: "Clear " + modelData.label
                                                onClicked: {
                                                    if (modelData.key === "glow") lab.pathGlow = "";
                                                    else if (modelData.key === "normal") lab.pathNormal = "";
                                                }
                                            }

                                            Button {
                                                text: "Browse…"
                                                Accessible.name: "Browse for " + modelData.label
                                                onClicked: {
                                                    lab.activeLayerTarget = modelData.key;
                                                    layerFileDialog.open();
                                                }
                                            }
                                        }

                                        Rectangle {
                                            Layout.fillWidth: true
                                            height: 1
                                            color: lab.colBorderSoft
                                            visible: index < 3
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
                                highlighted: !lab.buildOk
                                icon.name: "system-run"
                                icon.color: "transparent"
                                enabled: !lab.building && lab.computedId.length > 0 && lab.requiredLayersReady
                                text: lab.building ? "Compiling…" : "Compile & Install"
                                onClicked: lab.startCompile()
                            }
                        }

                        // Build log box
                        TextPanel {
                            panelHeight: 126
                            text: lab.buildLog.length > 0 ? lab.buildLog : "Ready to compile."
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

                        // Test locally
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Label {
                                text: "Test Locally"
                                font.bold: true
                                font.pixelSize: 13
                                Layout.fillWidth: true
                            }
                            Button {
                                icon.name: "folder-open"
                                icon.color: "transparent"
                                enabled: lab.builtPresetDir.length > 0
                                text: "Open folder"
                                onClicked: bridge.openPath(lab.builtPresetDir)
                            }
                            Button {
                                highlighted: lab.buildOk
                                icon.name: "view-preview"
                                icon.color: "transparent"
                                enabled: lab.buildOk && lab.builtDeviceId.length > 0
                                text: "Preview on stage"
                                onClicked: {
                                    lab.previewPresetRequested(lab.builtDeviceId);
                                    lab.close();
                                }
                            }
                        }

                        Rectangle { Layout.fillWidth: true; height: 1; color: lab.colBorderSoft }

                        // Contribute (PR)
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Label { text: "Contribute to linux-keyboard-presets"; font.bold: true; font.pixelSize: 13 }
                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                font.pixelSize: 12
                                color: lab.colMuted
                                text: "Export into your linux-keyboard-presets clone (index.json updates automatically), copy the PR template, and open a PR."
                            }

                            CheckBox {
                                text: "Include source/ layers in exported bundle"
                                checked: lab.exportIncludeSource
                                onToggled: lab.exportIncludeSource = checked
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                Button {
                                    icon.name: "document-export"
                                    icon.color: "transparent"
                                    enabled: lab.buildOk && (lab.builtDeviceId.length > 0 || lab.computedId.length > 0)
                                    text: "Export bundle…"
                                    onClicked: exportPrDialog.open()
                                }
                                Button {
                                    icon.name: "edit-copy"
                                    enabled: lab.computedId.length > 0 || lab.builtDeviceId.length > 0
                                    text: "Copy PR template"
                                    onClicked: lab.copyPrTemplate()
                                }
                                Button {
                                    icon.name: "internet-web-browser"
                                    text: "Open GitHub PR"
                                    onClicked: bridge.openPath("https://github.com/hireri/linux-keyboard-presets/compare")
                                }
                                Item { Layout.fillWidth: true }
                            }
                        }
                    }
                }
            }

            // Step navigation bar (wizard steps only)
            RowLayout {
                Layout.fillWidth: true
                visible: lab.stepIndex > 0
                spacing: 8
                Button {
                    icon.name: "go-previous"
                    text: lab.stepIndex === 1 ? "Presets" : "Back"
                    onClicked: {
                        if (lab.stepIndex === 1) lab.refreshInstalledPresets();
                        lab.stepIndex--;
                    }
                }
                Item { Layout.fillWidth: true }
                Button {
                    icon.name: "go-next"
                    text: "Next"
                    visible: lab.stepIndex > 0 && lab.stepIndex < 4
                    highlighted: true
                    onClicked: lab.stepIndex++
                }
            }
        }
    }

    component LabIconButton: ToolButton {
        icon.width: 16; icon.height: 16
        implicitWidth: 30; implicitHeight: 30
        topInset: 0; bottomInset: 0; leftInset: 0; rightInset: 0
        topPadding: 4; bottomPadding: 4; leftPadding: 4; rightPadding: 4
    }

    component TextPanel: Rectangle {
        id: textPanel
        property string text: ""
        property real panelHeight: 150
        property color panelColor: lab.colBase

        Layout.fillWidth: true
        implicitHeight: panelHeight
        radius: Math.min(8, lab.uiRadius)
        color: panelColor
        border.color: lab.colBorder
        border.width: 1
        clip: true

        ScrollView {
            id: panelScroll
            anchors.fill: parent
            anchors.margins: 8
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

            TextEdit {
                width: panelScroll.availableWidth
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.Wrap
                color: lab.colText
                font.family: "monospace"
                font.pixelSize: 11
                text: textPanel.text
            }
        }
    }
}
