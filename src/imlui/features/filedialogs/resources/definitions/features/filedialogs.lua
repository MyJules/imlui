---@meta imlui_feature_filedialogs
-- The filedialogs feature's editor definitions (imlui_add_app's FEATURES filedialogs): written next to imlui.lua as
-- feature_filedialogs.lua by the Lua definitions step when the program links the feature. Shipped with the feature's
-- files as imlui:/definitions/features/filedialogs.lua.

---A file type a dialog offers: `{ name = "Images", extensions = { "png", "jpg" } }` (`"*"`: every file).
---@class FileFilter
---@field name string
---@field extensions string[]

---What `pickFolder` takes.
---@class FolderDialogOptions
---@field folder? string Where it opens; by default the system decides.
---@field title? string The dialog's title.

---What `pickFile` and `pickFiles` take.
---@class FileDialogOptions: FolderDialogOptions
---@field filters? FileFilter[] The file types offered; by default every file.

---What `pickSaveFile` takes.
---@class SaveDialogOptions: FileDialogOptions
---@field name? string The file name suggested, with its extension.

---Asks the user for a file with the system's dialog. The future's value is the path (on Android a `content://` URI), nil
---when they cancelled; it fails when the dialog can't be shown. One dialog at a time: nil at once while one is open.
---
---Needs `FEATURES filedialogs` (docs/features.md).
---@param options? FileDialogOptions
---@return Future<string?>
function pickFile(options) end

---Asks for one or more files: a list of paths, nil when the user cancelled.
---
---Needs `FEATURES filedialogs` (docs/features.md).
---@param options? FileDialogOptions
---@return Future<string[]?>
function pickFiles(options) end

---Asks where to save a file: the path to write to, nil when the user cancelled.
---
---Needs `FEATURES filedialogs` (docs/features.md).
---@param options? SaveDialogOptions
---@return Future<string?>
function pickSaveFile(options) end

---Asks for a folder: its path, nil when the user cancelled.
---
---Needs `FEATURES filedialogs` (docs/features.md).
---@param options? FolderDialogOptions
---@return Future<string?>
function pickFolder(options) end

---The contents of a user's file (a dialog's, a dropped one), by its absolute path: nil and a message when it can't be read.
---
---Needs `FEATURES filedialogs` (docs/features.md).
---@param path string
---@return string? bytes
---@return string? message
function readFile(path) end

---Replaces the contents of a user's file, or makes it: false and a message when it can't be written.
---
---Needs `FEATURES filedialogs` (docs/features.md).
---@param path string An absolute path.
---@param bytes string
---@return boolean ok
---@return string? message
function writeFile(path, bytes) end

ui.pickFile = pickFile
ui.pickFiles = pickFiles
ui.pickSaveFile = pickSaveFile
ui.pickFolder = pickFolder
ui.readFile = readFile
ui.writeFile = writeFile

---@class imlui.native
---@field pickFile fun(options?: FileDialogOptions): Future<string?>?, string? Backs `pickFile()`: nil and the message for a bad option.
---@field pickFiles fun(options?: FileDialogOptions): Future<string[]?>?, string? Backs `pickFiles()`.
---@field pickSaveFile fun(options?: SaveDialogOptions): Future<string?>?, string? Backs `pickSaveFile()`.
---@field pickFolder fun(options?: FolderDialogOptions): Future<string?>?, string? Backs `pickFolder()`.
---@field readFile fun(path: string): string?, string?, true? Backs `readFile()`; the third result marks a bad argument.
---@field writeFile fun(path: string, bytes: string): true?, string?, true? Backs `writeFile()`, likewise.
---@field injectFileDialogs fun(on: boolean) The file dialogs are shown nowhere and wait for `answerFileDialog` (UI tests); false or a new Lua state: the system's again.
---@field openFileDialog fun(): { kind: "file"|"files"|"save"|"folder", filters: FileFilter[], folder: string?, name: string?, title: string? }? The injected dialog that is open.
---@field answerFileDialog fun(answer: string|string[]|nil, error?: string): boolean Closes the injected dialog: the path(s), nil for a cancel, or nil and why it failed. False when none is open.
---@field shownFileDialog fun(): { number: integer, kind: "file"|"files"|"save"|"folder", filters: FileFilter[], folder: string?, name: string?, title: string? }? The dialog imlui's own picker has to show, where no system's dialogs are in use (a terminal); `number` is new for each. Only in a program with the `tui` backend.
---@field shownFileDialogNumber fun(): integer? The `number` of `shownFileDialog()`'s dialog, without building its table: nil when none is up. Only in a program with the `tui` backend.
---@field closeFileDialog fun(number: integer, answer: string|string[]|nil): boolean The user's answer in the picker: the path(s), nil for a cancel. False when that dialog isn't open any more. Only in a program with the `tui` backend.
---@field startFolder fun(folder?: string): Future<string> Where the picker opens, looked for in the background: `folder` when it is one, else the last pick's, the working directory or the home folder; one on a drive that isn't answering is passed over. Fails with "The drive isn't answering" when no answer comes within a few seconds. Only in a program with the `tui` backend.
---@field listFolder fun(path: string): Future<{ path: string, parent: string?, entries: { name: string, folder: boolean, hidden: boolean, size: integer? }[] }> A folder's contents, read in the background: folders first, then by name. Fails with a message for the user: "The drive isn't answering" when no answer comes within a few seconds, and at once while its drive's last call hasn't come back. Only in a program with the `tui` backend.
---@field folderPlaces fun(): { name: string, path: string }[] The home folder, then the drives on Windows, "/" elsewhere. Only in a program with the `tui` backend.
---@field resolvePath fun(folder: string?, typed: string): Future<{ path: string, kind: "file"|"folder"|nil }> What a typed path means in `folder` (nil: where the picker opens), looked at in the background: the path and its kind, nil for nothing there. Fails with why it can't be a path, or with "The drive isn't answering". Only in a program with the `tui` backend.
---@field parentFolder fun(path: string): string? The folder around `path`, from its text alone (no drive is asked): nil above a root or a network share. Only in a program with the `tui` backend.
