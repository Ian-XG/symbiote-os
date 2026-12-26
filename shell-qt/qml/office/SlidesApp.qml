import QtQuick
import Symbiote
import Symbiote.Parts as Parts

AppWindow {
    id: win
    width: 1000
    height: 680
    title: "Slides"
    Parts.Deck { id: file }
}
