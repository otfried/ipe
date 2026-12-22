----------------------------------------------------------------------
-- Import a raster from an external generator (desktop only).
-- SPDX-License-Identifier: GPL-3.0-or-later
----------------------------------------------------------------------

label = "Generate image"
about = "Run a trusted local Python generator and insert its result."

function run(model)
  local script = _G.os.getenv("IPE_IMAGE_GENERATOR")
  if config.platform == "web" or not script or not _G.io.popen then
    model:warning("Set IPE_IMAGE_GENERATOR before starting desktop Ipe")
    return
  end
  local folder = script:match("^(.*[/\\])")
  if not folder or not (folder:match("^/") or folder:match("^%a:[/\\]")) then
    model:warning("Use an absolute generator path")
    return
  end
  if model.attributes.externalimages and not model.file_name then
    model:warning("Save the document before inserting external images")
    return
  end

  -- Keep filenames out of the shell command, including on Windows.
  local python = config.platform == "win" and "python" or "python3"
  local command = python .. [[ -I -X utf8 -c "import os,runpy; runpy.run_path(os.environ['IPE_IMAGE_GENERATOR'],run_name='__main__')"]]
  local pipe = _G.io.popen(command, "r")
  if not pipe then
    model:warning("Cannot start image generator")
    return
  end
  local path = pipe:read("*l")
  local extra = pipe:read("*l")
  if not pipe:close() or extra then
    model:warning("Image generation failed")
    return
  end
  if not path or path == "" then return end
  local suffix = path:lower():match("%.(%w+)$")
  if path:match("^(.*[/\\])") ~= folder or
     (suffix ~= "png" and suffix ~= "jpg" and suffix ~= "jpeg") then
    model:warning("Expected a PNG or JPEG next to the generator")
    return
  end
  local image = model:readImage(path)
  if image then model:creation("insert generated image", image) end
end
