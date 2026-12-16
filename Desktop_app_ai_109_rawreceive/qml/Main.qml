import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    visible: true
    width: 1280
    height: 780
    minimumWidth: 900
    minimumHeight: 560
    title: "OpenIPC Phone Bridge - RAW Receive 1.9.0 AI"
    color: "#0b0f14"

    property color panel: "#111820"
    property color border: "#263340"
    property color textMain: "#e8f1fa"
    property color textMuted: "#94a7b8"
    property color accent: "#62d9ff"

    Image {
        id: videoSurface
        objectName: "videoSurface"
        anchors.fill: parent
        anchors.margins: 92
        fillMode: cropCheck.checked ? Image.PreserveAspectCrop : Image.PreserveAspectFit
        rotation: rotateCheck.checked ? 180 : 0
        cache: false
        source: bridge.frameRevision > 0 ? "image://bridge/frame?" + bridge.frameRevision : ""
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 76
        color: panel
        border.color: border

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 24
            anchors.rightMargin: 24
            spacing: 18

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Label { text: "OPENIPC PHONE BRIDGE"; color: accent; font.pixelSize: 12; font.bold: true }
                Label { text: "PixelPilot raw RTP -> Windows - YOLO11n"; color: textMain; font.pixelSize: 18 }
            }

            Label { text: bridge.status; color: textMuted; elide: Text.ElideRight; Layout.maximumWidth: 360 }
            Label { text: hardware.summary; color: textMuted; elide: Text.ElideRight; Layout.maximumWidth: 420 }
            Button { text: "Start receiver"; onClicked: bridge.start(Number(portField.text)) }
            Button { text: "Stop"; onClicked: bridge.stop() }
        }
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 92
        color: panel
        border.color: border

        ColumnLayout {
            anchors.fill: parent
            anchors.leftMargin: 24
            anchors.rightMargin: 24
            anchors.topMargin: 6
            anchors.bottomMargin: 6
            spacing: 6

            RowLayout {
                Layout.fillWidth: true
                spacing: 14

                Label { text: "UDP port"; color: textMuted }
                TextField {
                    id: portField
                    text: "47002"
                    Layout.preferredWidth: 100
                    color: "#17212b"
                    font.pixelSize: 14
                    selectionColor: accent
                    selectedTextColor: "#ffffff"
                    selectByMouse: true
                    background: Rectangle {
                        radius: 3
                        color: "#eaf1f6"
                        border.width: portField.activeFocus ? 2 : 1
                        border.color: portField.activeFocus ? accent : "#7790a4"
                    }
                }
                CheckBox {
                    id: cropCheck
                    text: "Crop PixelPilot chrome"
                    checked: false
                    spacing: 8
                    contentItem: Text {
                        leftPadding: cropCheck.indicator.width + cropCheck.spacing
                        text: cropCheck.text
                        color: textMain
                        font.pixelSize: 14
                        verticalAlignment: Text.AlignVCenter
                    }
                    indicator: Rectangle {
                        implicitWidth: 20
                        implicitHeight: 20
                        x: cropCheck.leftPadding
                        y: (cropCheck.height - height) / 2
                        radius: 3
                        color: cropCheck.checked ? accent : "#1b2631"
                        border.width: 1
                        border.color: cropCheck.checked ? accent : "#a9bac9"
                        Rectangle { visible: cropCheck.checked; x: 4; y: 10; width: 6; height: 2; color: "#071018"; rotation: 45 }
                        Rectangle { visible: cropCheck.checked; x: 8; y: 8; width: 10; height: 2; color: "#071018"; rotation: -45 }
                    }
                }
                CheckBox {
                    id: rotateCheck
                    text: "Rotate 180 deg"
                    checked: false
                    spacing: 8
                    contentItem: Text {
                        leftPadding: rotateCheck.indicator.width + rotateCheck.spacing
                        text: rotateCheck.text
                        color: textMain
                        font.pixelSize: 14
                        verticalAlignment: Text.AlignVCenter
                    }
                    indicator: Rectangle {
                        implicitWidth: 20
                        implicitHeight: 20
                        x: rotateCheck.leftPadding
                        y: (rotateCheck.height - height) / 2
                        radius: 3
                        color: rotateCheck.checked ? accent : "#1b2631"
                        border.width: 1
                        border.color: rotateCheck.checked ? accent : "#a9bac9"
                        Rectangle { visible: rotateCheck.checked; x: 4; y: 10; width: 6; height: 2; color: "#071018"; rotation: 45 }
                        Rectangle { visible: rotateCheck.checked; x: 8; y: 8; width: 10; height: 2; color: "#071018"; rotation: -45 }
                    }
                }
                Label { text: "YOLO sensitivity"; color: textMuted }
                Slider {
                    id: sensitivitySlider
                    from: 0.05
                    to: 0.99
                    value: detector.sensitivity
                    stepSize: 0.01
                    Layout.preferredWidth: 140
                    onMoved: detector.setSensitivity(value)
                }
                Label {
                    text: Math.round(sensitivitySlider.value * 100) + "%"
                    color: textMain
                    Layout.preferredWidth: 40
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 24
                Button {
                    text: detector.legacySensitivity ? "Sensitivity: old" : "Sensitivity: new"
                    onClicked: detector.setLegacySensitivity(!detector.legacySensitivity)
                    ToolTip.visible: hovered
                    ToolTip.text: detector.legacySensitivity
                        ? "Old mode: confidence >= 100% - slider"
                        : "New mode: confidence >= slider"
                }
                Label {
                    id: optimizationLabel
                    text: hardware.optimizationSummary
                    color: textMuted
                    elide: Text.ElideRight
                    clip: true
                    Layout.fillWidth: true
                    Layout.minimumWidth: 140
                }
                Label {
                    id: statsLabel
                    text: bridge.stats
                    color: textMuted
                    elide: Text.ElideRight
                    clip: true
                    Layout.preferredWidth: 420
                    Layout.minimumWidth: 260
                    Layout.maximumWidth: 600
                    horizontalAlignment: Text.AlignRight
                }
            }
        }
    }

    Label {
        anchors.centerIn: parent
        visible: !bridge.running
        text: "Start the receiver, then configure PixelPilot raw forwarding or OPB Raw Relay to this laptop."
        color: textMuted
        font.pixelSize: 16
    }
}
