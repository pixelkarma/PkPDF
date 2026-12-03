# PkPDF

PkPDF is a small PDF viewer using C++20, Qt 6 Widgets, and MuPDF. Each open PDF has its own window. Double-click a thumbnail to open its preview on the right. Select pages with Ctrl-click or Shift-click.

Use the View menu to switch between Grid, Single Pages, and Facing Pages. Facing Pages starts with page 1 on the right, followed by spreads 2–3, 4–5, and so on, with inner edges meeting.

Open **File → New Bucket** to collect pages from multiple documents. Between windows, dragging copies pages by default. Hold Ctrl when dropping to move them. Within a document, dragging moves pages by default, and holding Ctrl copies them. Right-click for Cut, Copy, and Paste, or use the standard keyboard shortcuts. **File → Create Document** exports the bucket in page order, and **Create Document from Selection** exports only the selected pages. Export assembles page content without carrying over annotations or form fields.

**File → New Empty Document** opens an unsaved window. Use **Save As** when the pages are ready.

## Build and run

Install CMake 3.20 or newer, a C++20 compiler, Qt 6 Widgets development files, and the MuPDF headers and shared library. On Fedora the development packages are `qt6-qtbase-devel` and `mupdf-devel`.

```sh
cmake -S . -B build
cmake --build build
./build/PkPDF
```

Use **File → Open** or pass PDF paths on the command line.

### Haiku x86_64

From the project directory, install the build dependencies through HaikuPorts and build with Ninja.

```sh
pkgman install cmake ninja qt6_base_devel mupdf_devel
cmake -S . -B build -G Ninja
cmake --build build
./build/PkPDF
```

## Code layout

- `viewer_window` owns the split view and applies document commands.
- `viewer_menus` connects each menu to window commands. The Pages menu and context menu share their `QAction` objects.
- `viewer_dialogs` builds the settings, metadata, password, and merge-order dialogs and returns the user's choices.
- `viewer_settings` owns preferences and recent-document history.
- `page_model` provides the numbered grid items and caches thumbnails as they are requested.
- `page_list` handles thumbnail layouts and the drop menu.
- `pdf_document` owns the MuPDF document and renders pages. MuPDF headers are confined to its implementation.
# PkPDF
