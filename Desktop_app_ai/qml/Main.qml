import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    visible: true
    width: 1280
    height: 780
    minimumWidth: 900
    minimumHeight: 560
    title: "OpenIPC Phone Bridge"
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
                Label { text: "Android PixelPilot -> Windows · YOLO11n"; color: textMain; font.pixelSize: 18 }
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
        height: 66
        color: panel
        border.color: border

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 24
            anchors.rightMargin: 24
            spacing: 14

            Label { text: "UDP port"; color: textMuted }
            TextField {
                id: portField
                text: "47002"
                Layout.preferredWidth: 100
                color: textMain
                selectByMouse: true
            }
            CheckBox { id: cropCheck; text: "Crop PixelPilot chrome"; checked: false; palette.text: textMain }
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
            Label {
                text: hardware.optimizationSummary
                color: textMuted
                elide: Text.ElideRight
                Layout.preferredWidth: 260
                Layout.maximumWidth: 300
            }
            Label { text: bridge.stats; color: textMuted; Layout.fillWidth: true; horizontalAlignment: Text.AlignRight }
        }
    }

    Label {
        anchors.centerIn: parent
        visible: !bridge.running
        text: "Start the receiver, then enter this laptop IP in OpenIPC Phone Bridge on Android."
        color: textMuted
        font.pixelSize: 16
    }
}
