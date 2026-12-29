-- imlui._features.gallery: the gallery feature's part of the DSL, internal (not a module for scripts).
-- src/resources/imlui.lua runs it once per Lua state, after the core's parts, when the program links the feature
-- (imlui_add_app's FEATURES gallery), with `ui` and `dsl` (what the parts share: see "The parts" and "The optional
-- features" there). Its native functions are the feature's (src/imlui/features/gallery/lua_functions.cppm).
local ui, dsl = ...
if type(dsl) ~= "table" then
    error("imlui._features.gallery is a part of the DSL, not a module: require \"imlui\"", 2)
end
local native = dsl.native

local formats = { jpeg = ".jpg", png = ".png" }
local optionTypes = {
    name = { string = true },
    album = { string = true, boolean = true },
    format = { string = true },
    move = { boolean = true },
}

--- Raises at the line that called saveToGallery().
local function bad(message, ...) error("saveToGallery: " .. message:format(...), 3) end

--- The ending of a file's name with its dot, in lower case and one for each format; "" for none.
local function endingOf(name)
    local ending = (name:match("%.%w+$") or ""):lower()
    return ending == ".jpeg" and ".jpg" or ending
end

--- saveToGallery(source, { name, album, format, move }) -> future of { path, name, album }: puts a picture or a video
--- where the user's others are. `source`: a Picture, what Camera:record() gave, or a file's full path.
function ui.saveToGallery(source, options)
    if options ~= nil and type(options) ~= "table" then bad("a table of options expected, got %s", type(options)) end
    options = options or {}
    for key, value in pairs(options) do
        local types = optionTypes[key]
        if not types then bad("unknown field '%s' (name, album, format, move)", tostring(key)) end
        if not types[type(value)] then bad("`%s` can't be a %s", key, type(value)) end
    end
    local album = options.album
    if album == true or album == "" then bad("`album` must be a name, or false for none") end
    if album == false then album = "" end

    local picture = type(source) == "userdata" and source.encode ~= nil
    local recorded = type(source) == "table" and type(source.path) == "string"
    local path = recorded and source.path or source
    local ending -- as the file has it
    if picture then
        local format = options.format or "jpeg"
        ending = formats[format] or bad("`format` must be \"jpeg\" or \"png\", got \"%s\"", format)
        if options.move ~= nil then bad("`move` is for a file: a Picture has none") end
    elseif type(path) == "string" then
        if options.format ~= nil then bad("`format` is for a Picture: a file is saved as it is") end
        if not native.galleryKind(path) then bad("'%s' has no picture's or video's ending", path) end
        ending = path:match("%.%w+$")
    else
        bad("a Picture, a recording or a file's path expected, got %s", type(source))
    end

    local name = options.name
    if not name then
        name = os.date((native.galleryKind(ending) == "video" and "VID" or "IMG") .. "_%Y%m%d_%H%M%S") .. ending
    elseif endingOf(name) ~= endingOf(ending) then
        if native.galleryKind(name) then bad("the name '%s' has another ending than its file, '%s'", name, ending) end
        name = name .. ending
    end
    local problem = native.galleryProblem(name, album)
    if problem then bad("%s", problem) end

    if picture then
        return source:encode(options.format or "jpeg"):next(function(bytes)
            return (assert(native.savePictureToGallery(bytes, name, album)))
        end)
    end
    if recorded and ui.platform == "web" then -- the browser has it: a recording is a download there
        local f = ui.future()
        f:resolve { path = path, name = path, album = "" }
        return f
    end
    local f, err = native.saveFileToGallery(path, options.move == true, name, album)
    if not f then bad("%s", err) end
    return f
end
