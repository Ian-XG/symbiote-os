import QtQuick 2.5
import calamares.slideshow 1.0

/* The installer's slideshow. Deliberately plain: someone reading this is
   waiting for a disk to be written and wants to know what they are getting,
   not to be sold to. */
Presentation {
    id: presentation

    Timer {
        interval: 12000
        running: presentation.activatedInCalamares
        repeat: true
        onTriggered: presentation.goToNextSlide()
    }

    Slide {
        Rectangle { anchors.fill: parent; color: "#ffffff" }
        Image {
            anchors.fill: parent
            source: "slide.png"
            fillMode: Image.PreserveAspectCrop
        }
        Column {
            anchors.horizontalCenter: parent.horizontalCenter
            y: parent.height * 0.68
            spacing: 10
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: "symbiote os"
                color: "#000000"
                font.family: "Inter"
                font.weight: Font.Thin
                font.pixelSize: 34
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: "Debian underneath. Everything the interface shows is measured."
                color: "#444444"
                font.family: "Inter"
                font.weight: Font.Light
                font.pixelSize: 13
            }
        }
    }

    Slide {
        Rectangle { anchors.fill: parent; color: "#ffffff" }
        Column {
            anchors.centerIn: parent
            spacing: 22
            Text {
                text: "After installing"
                color: "#000000"
                font.family: "Inter"
                font.weight: Font.Thin
                font.pixelSize: 26
            }
            Grid {
                columns: 2
                columnSpacing: 36
                rowSpacing: 10
                Repeater {
                    model: [
                        "Super", "applications",
                        "Ctrl+Alt+T", "terminal",
                        "Super+W", "wireless",
                        "Super+L", "session and power",
                        "Escape", "close the top panel"
                    ]
                    Text {
                        text: modelData
                        color: index % 2 ? "#444444" : "#000000"
                        font.family: index % 2 ? "Inter" : "JetBrains Mono"
                        font.weight: Font.Light
                        font.pixelSize: 13
                    }
                }
            }
        }
    }
}
