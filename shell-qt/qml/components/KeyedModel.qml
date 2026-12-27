import QtQuick

/* A list that is changed in place to match another.
 *
 * Each row of `want` has a `key`. What is still wanted keeps its row on the
 * screen, with whatever is typed or open in it; only what is new is made and
 * only what is gone is thrown away. */
ListModel {
    /** The last row that is a heading, or -1. */
    function lastHead() {
        for (var i = count - 1; i >= 0; i--) if (get(i).kind === "head") return i
        return -1
    }
    function sync(want) {
        for (var n = 0; n < want.length; n++) {
            var j = n
            while (j < count && get(j).key !== want[n].key) j++
            if (j === count) { insert(n, want[n]); continue }
            if (j !== n) move(j, n, 1)
            for (var role in want[n])
                if (get(n)[role] !== want[n][role]) setProperty(n, role, want[n][role])
        }
        if (count > want.length) remove(want.length, count - want.length)
    }
}
