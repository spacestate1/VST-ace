## vst-ace 0.4.0

VST3 plug-ins keep their sound, native editors behave like part of the window, and the tracker records to WAV.

**New**
- **VST3 and bridged plug-ins save their own state.** A session or song brings back the plug-in's full sound (component and controller state), not only its parameters.
- **Native editors fill the pane and follow the window.** A resizable Linux VST3 editor resizes with the window in pestudio and the studios. A plug-in's own size choice (its scale menu or corner handle) becomes the new 100%. Ctrl+wheel over an editor zooms it.
- **The tracker records to WAV.** *Rec* asks for the whole song or one part, how many times through (or until Stop), how long to let it ring out, and where to save the WAV. It records everything the studio plays and stops by itself. Recording notes into the pattern is now the *Take* button (F7, as before).
- **Songs reopen the synths they were saved with.** A song that played `paralogy64.dll` reopens that file, not another Paralogy. Each sound goes back to the tab its track plays. Saving says which synths' sounds could not be read.

**Fixed**
- **Stuck notes on VST3.** Panic, Stop, switching plug-ins and changing MIDI channel now release every sounding VST3 note. CC 123 does nothing to a VST3. More than 64 events in one block are carried over instead of dropped, and several note sources at once can no longer lose a note-off.
- **Editor input.** Shift-drag fine adjustment, Ctrl-click reset, right and middle double-clicks, navigation and function keys, punctuation, and touchpad scrolling now reach Windows and macOS editors correctly.
- **Crashes and drawing.** Closing a tab or quitting with a native editor open no longer crashes the Qt studio. An editor larger than its pane no longer paints over the tab bar and piano.
- **Tracker.**
  - Re-routing, tempo changes and panic no longer leave notes held, lose a MIDI clock pulse, or drop the count-in's clicks.
  - Undo keeps each track's routing and settings.
  - Notes below C-0 save, load and transpose correctly.
  - Paste works after a pattern was shortened under the cursor.
