# Notes

[Index](INDEX.md) · [Русский](../ru/NOTES.md) · [Ignite project](../../examples/notes/project.json)

[Install](APP-QUICKSTART.md) `flint.notes` and open **Notes**. The watch can keep four notes of up to 14 characters each. Labels use the watch language at launch. Touch input and text handling require [CapTouchBounds and CapUtf8Cursor](LUA-API.md). You can still edit a note after switching languages. Each letter, including Ё, counts as one character.

![Entering a shopping note on Spark](notes.png)

1. Tap **+ New note**. When all four rows are full, delete a note to make room.
2. Tap letters to type. **→** cycles through pages of letters. **РУ**, **123** and **EN** switch layouts. On the number pad, **0** replaces the right arrow. Use **Space** between words and **←** to erase the last character. At **14/14**, erase a character before typing more.
3. Tap **Save**. The top left arrow discards edits. Leaving the app discards the draft.
4. Tap a row to read it. Tap **Edit** to append text or erase characters from the end. To remove a note, tap **Delete** on the left, check the text and confirm higher up on the right. Tapping the same spot on the left cancels removal.

If **Save** changes to **Retry** or **Write failed** appears during removal, wait one second and try again. Ignite allows one successful write per second. The previous text stays saved until a write succeeds. A **Read failed** note cannot be changed or deleted. This also applies if the text cannot be fully reconstructed with the Notes keyboard. Reopen Notes after storage recovers.

Notes use local, unencrypted package storage. Uninstalling the package erases all notes.
