----------------------------------------------------------------------
-- symbols and gradients ipelet
----------------------------------------------------------------------
--[[

    This file is part of the extensible drawing editor Ipe.
    Copyright (c) 1993-2026 Otfried Cheong

    Ipe is free software; you can redistribute it and/or modify it
    under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 3 of the License, or
    (at your option) any later version.

    As a special exception, you have permission to link Ipe with the
    CGAL library and distribute executables, as long as you follow the
    requirements of the Gnu General Public License in regard to all of
    the software in the executable aside from CGAL.

    Ipe is distributed in the hope that it will be useful, but WITHOUT
    ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
    or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public
    License for more details.

    You should have received a copy of the GNU General Public License
    along with Ipe; if not, you can find it at
    "http://www.gnu.org/copyleft/gpl.html", or write to the Free
    Software Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.

--]]

label = "Symbols and gradients"

category = "Styles"

revertOriginal = _G.revertOriginal

about = [[
Functions for creating, using, and editing symbols and gradients.

This ipelet is part of Ipe.
]]

V = ipe.Vector
current_symbol = nil
current_group = nil
current_element = nil

----------------------------------------------------------------------

PASTETOOL = {}
PASTETOOL.__index = PASTETOOL

function PASTETOOL:new(model, name)
  local tool = {}
  _G.setmetatable(tool, PASTETOOL)
  tool.model = model
  tool.pos = model.ui:pos()
  tool.name = name
  tool.size = 1
  if name:match("%(s?f?p?x%)$") then
    tool.size = model.doc:sheets():find("symbolsize",
					model.attributes.symbolsize)
  end
  local obj = model.doc:sheets():find("symbol", name)
  model.ui:pasteTool(obj, tool)
  tool.setColor(1.0, 0, 0)
  return tool
end

function PASTETOOL:mouseButton(button, modifiers, press)
  self.model.ui:finishTool()
  local obj = ipe.Reference(self.model.attributes, self.name, self.pos)
  self.model:creation("create symbol", obj)
end

function PASTETOOL:mouseMove(button, modifiers)
  self.pos = self.model.ui:pos()
  self.setMatrix(ipe.Matrix(self.size, 0, 0, self.size, self.pos.x, self.pos.y))
  self.model.ui:update(false) -- update tool
end

function PASTETOOL:key(code, modifiers, text)
  if text == "\027" then
    self.model.ui:finishTool()
    return true
  else
    return false
  end
end

----------------------------------------------------------------------

-- Take a symbol 'name' and draw it in an invisible Ipe document,
-- then turn it into a bitmap
function symbol_preview(model, name, width, shrink)
  local box = ipe.Rect()
  model.doc:sheets():find("symbol", name):addToBBox(box, ipe.Matrix(), false)
  -- Symbols with an 'x' in the parentheses at the end of their name (marks and
  -- arrows) are magnified by the symbolsize of the reference.
  local scale = 1
  local letters = name:match("%(([^)]*)%)$")
  if letters and letters:find("x", 1, true) then
    scale = model.doc:sheets():find("symbolsize", model.attributes.symbolsize)
  end
  local pixels_per_point =
    width / math.max(scale * box:width(), scale * box:height(), 1)
  -- invisible document to make pictures on
  local doc = ipe.Document()
  -- Give it our style sheets, so it knows the symbol,
  -- and place the symbol on its first page
  doc:replaceSheets(model.doc:sheets():clone())
  local p = doc[1]
  p:insert(nil, ipe.Reference(model.attributes, name, ipe.Vector(0, 0)),
           1, "alpha")
  local bitmap = model.ui:renderPage(doc, 1, 1, "png", nil,
				     pixels_per_point, true, false)
  return { bitmap=bitmap, zoom=shrink }
end

----------------------------------------------------------------------

function select_symbol(model)
  local s = model.doc:sheets():allNames("symbol")
  local symbolsByGroup = {}
  for _, sym in ipairs(s) do
    local i = sym:find("/")
    local g, n
    if i then
      g = sym:sub(1, i-1)
      n = sym:sub(i+1)
    else
      g = ""
      n = sym
    end
    if not symbolsByGroup[g] then
      symbolsByGroup[g] = {}
    end
    local sbg = symbolsByGroup[g]
    sbg[#sbg+1] = n
  end
  local groups = {}
  for g,sbg in pairs(symbolsByGroup) do
    groups[#groups+1] = g
  end
  table.sort(groups)
  local d = ipeui.Dialog(model.ui:win(), "Use symbol")

  local function show_preview(d)
    -- show the picture of the selected symbol, in whichever group
    local g = groups[current_group]
    -- the selected symbol
    local selected = symbolsByGroup[g][d:get("select")]
    local name = (g ~= "") and (g .. "/" .. selected) or selected
    local image_spec = symbol_preview(model, name, 200, 2)
    d:set("preview", image_spec)
  end

  groups.action = function (d)
            local g = d:get("group")
		    if g ~= current_group then
		       current_group = g
		       local syms = symbolsByGroup[groups[g]]
		       d:set("select", syms)
			   show_preview(d)
		    end
		  end

  d:add("label", "label", { label = "Select symbol" }, 1, 1, 1, 3)
  d:add("group", "combo", groups, 2, 1, 1, 3)
  if current_group == nil or current_group > #groups then current_group = 1 end
  d:set("group", current_group)

  local symbols = symbolsByGroup[groups[current_group]]
  symbols.action = show_preview
  d:add("select", "combo", symbols, 3, 1, 1, 3)

  d:add("preview", "image",
        { width=120, height=120, value={ text="No preview yet" } },
        1, 4, 3, 1)

  if current_element and current_element <= #symbols then
    d:set("select", current_element)
  end

  show_preview(d)

  d:addButton("ok", "&Ok", "accept")
  d:addButton("cancel", "&Cancel", "reject")
  d:setStretch("column", 1, 1)
  local ok = d:execute()
  if not ok then return end
  current_element = d:get("select")
  local g = groups[current_group]
  local sym = symbolsByGroup[g][current_element]
  if g ~= "" then g = g .. "/" end
  return g .. sym
end

function use_symbol(model, num)
  local name = select_symbol(model)
  if not name then return end
  if num == 1 then
    PASTETOOL:new(model, name)
  else -- clone symbol
    local obj = model.doc:sheets():find("symbol", name)
    model:creation("clone symbol", obj)
  end
end

function use_current_symbol(model, num)
  if not current_symbol then
    model.ui:explain("current symbol has not been set")
  else
    PASTETOOL:new(model, current_symbol)
  end
end

function select_current_symbol(model, num)
  local name = select_symbol(model)
  if not name then return end
  current_symbol = name
end

----------------------------------------------------------------------

function create_symbol(model, num)
  local p = model:page()
  local prim = p:primarySelection()
  if not prim then model.ui:explain("no selection") return end
  local str = model:getString("Enter name of new symbol")
  if not str or str:match("^%s*$") then return end
  local name = str:match("^%s*%S+%s*$")
  local old = model.doc:sheets():find("symbol", name)
  if old then
    local r = ipeui.messageBox(model.ui:win(), "question",
			       "Symbol '" .. name .. "' already exists",
			       "Do you want to proceed?",
			       "okcancel")
    if r <= 0 then return end
  end

  if num == 3 then -- new stylesheet
    local sheet = ipe.Sheet()
    sheet:add("symbol", name, p[prim])
    local t = { label = methods[num].label,
		sheet = sheet,
	      }
    t.redo = function (t, doc)
	       doc:sheets():insert(1, t.sheet:clone())
	     end
    t.undo = function (t, doc)
	       doc:sheets():remove(1)
	     end
    model:register(t)
  else  -- top stylesheet
    local sheet = model.doc:sheets():sheet(1)
    local t = { label = methods[num].label,
		original = sheet:clone(),
		final = sheet:clone(),
	      }
    t.final:add("symbol", name, p[prim])
    t.redo = function (t, doc)
	       doc:sheets():remove(1)
	       doc:sheets():insert(1, t.final:clone())
	     end
    t.undo = function (t, doc)
	       doc:sheets():remove(1)
	       doc:sheets():insert(1, t.original:clone())
	     end
    model:register(t)
  end
end

----------------------------------------------------------------------

-- Return the stroke color of 'obj', resolving a symbolic color if needed.
local function gradient_stroke_color(model, obj)
  local c = model.doc:sheets():find("color", obj:get("stroke"))
  return string.format("%.6g %.6g %.6g", c.r, c.g, c.b)
end

-- Return the position of a mark (reference object), in page coordinates.
local function gradient_mark_position(obj)
  return obj:matrix() * obj:position()
end

-- Return the center and radius of a path object that is a single circle,
-- in page coordinates, or nil if the path isn't a circle.
local function gradient_circle_center_radius(obj)
  local shape = obj:shape()
  if #shape ~= 1 or shape[1].type ~= "ellipse" then return nil end
  local m = obj:matrix() * shape[1][1]
  local center = m:translation()
  local radius = (m * V(1, 0) - center):len()
  return center, radius
end

-- Create an axial or radial gradient from the stroke colors and the
-- geometry of the two selected objects: two marks (reference objects)
-- give an axial gradient between their positions, and two circles (path
-- objects whose shape is a single ellipse) give a radial gradient between
-- their boundaries.
function create_gradient(model, num)
  local p = model:page()
  local objs = {}
  for i, obj, sel, layer in p:objects() do
    if sel then objs[#objs + 1] = obj end
  end
  if #objs ~= 2 then
    model.ui:explain("you need to select exactly two circles or two marks")
    return
  end

  local type1, type2 = objs[1]:type(), objs[2]:type()
  local gtype, coords
  if type1 == "reference" and type2 == "reference" then
    local p1 = gradient_mark_position(objs[1])
    local p2 = gradient_mark_position(objs[2])
    gtype = "axial"
    coords = string.format("%.6g %.6g %.6g %.6g", p1.x, p1.y, p2.x, p2.y)
  elseif type1 == "path" and type2 == "path" then
    local c1, r1 = gradient_circle_center_radius(objs[1])
    local c2, r2 = gradient_circle_center_radius(objs[2])
    if not c1 or not c2 then
      model.ui:explain("the two selected paths are not circles")
      return
    end
    gtype = "radial"
    coords = string.format("%.6g %.6g %.6g %.6g %.6g %.6g",
			   c1.x, c1.y, r1, c2.x, c2.y, r2)
  else
    model.ui:explain("select exactly two circles (for a radial gradient), " ..
		      "or two marks (for an axial gradient)")
    return
  end

  local col1 = gradient_stroke_color(model, objs[1])
  local col2 = gradient_stroke_color(model, objs[2])

  local str = model:getString("Enter name of new gradient")
  if not str or str:match("^%s*$") then return end
  local name = str:match("^%s*(%S+)%s*$")
  if not name then
    model.ui:explain("gradient name must not contain spaces")
    return
  end
  if model.doc:sheets():has("gradient", name) then
    local r = ipeui.messageBox(model.ui:win(), "question",
			       "Gradient '" .. name .. "' already exists",
			       "Do you want to proceed?",
			       "okcancel")
    if r <= 0 then return end
  end

  local xml = string.format(
    '<ipestyle><gradient name="%s" type="%s" extend="yes" coords="%s">' ..
    '<stop offset="0" color="%s"/><stop offset="1" color="%s"/>' ..
    '</gradient></ipestyle>', name, gtype, coords, col1, col2)
  local temp = assert(ipe.Sheet(nil, xml))

  if num == 8 then -- new stylesheet
    local sheet = ipe.Sheet()
    sheet:addFrom(temp, "gradient", name)
    local t = { label = methods[num].label,
		sheet = sheet,
	      }
    t.redo = function (t, doc)
	       doc:sheets():insert(1, t.sheet:clone())
	     end
    t.undo = function (t, doc)
	       doc:sheets():remove(1)
	     end
    model:register(t)
  else  -- top stylesheet
    local sheet = model.doc:sheets():sheet(1)
    local t = { label = methods[num].label,
		original = sheet:clone(),
		final = sheet:clone(),
	      }
    t.final:addFrom(temp, "gradient", name)
    t.redo = function (t, doc)
	       doc:sheets():remove(1)
	       doc:sheets():insert(1, t.final:clone())
	     end
    t.undo = function (t, doc)
	       doc:sheets():remove(1)
	       doc:sheets():insert(1, t.original:clone())
	     end
    model:register(t)
  end
end

----------------------------------------------------------------------

function show_symbols(model)
  local s = model.doc:sheets():allNames("symbol")
  local symbolsByGroup = {}
  for _, sym in ipairs(s) do
    local i = sym:find("/")
    local g, n
    if i then
      g = sym:sub(1, i-1)
      n = sym:sub(i+1)
    else
      g = ""
      n = sym
    end
    if not symbolsByGroup[g] then
      symbolsByGroup[g] = {}
    end
    local sbg = symbolsByGroup[g]
    sbg[#sbg+1] = n
  end
  local groups = {}
  for g,sbg in pairs(symbolsByGroup) do
    groups[#groups+1] = g
  end
  table.sort(groups)
  local d = ipeui.Dialog(model.ui:win(), "Show symbols")

  local function show_preview()
    local g = groups[current_group]
    -- shows all symbols in the group
    local items = {}
    for _, s in ipairs(symbolsByGroup[g]) do
      local name = (g ~= "") and (g .. "/" .. s) or s
      local item = symbol_preview(model, name, 50, nil)
      item.label = s
      items[#items + 1] = item
    end
    items.readonly = true
    return items
  end

  groups.action = function (d)
    local g = d:get("group")
    if g ~= current_group then
      current_group = g
      d:set("sorter", show_preview())
    end
  end

  d:add("label", "label", { label = "Show symbols" }, 1, 1)
  d:add("group", "combo", groups, 2, 1)
  if current_group == nil or current_group > #groups then current_group = 1 end
  d:set("group", current_group)

  d:add("sorter", "sorter", show_preview(), 3, 1)

  d:addButton("ok", "&Ok", "accept")
  d:addButton("cancel", "&Cancel", "reject")
  d:setStretch("column", 1, 1)
  d:setStretch("row", 3, 1)
  local ok = d:execute({600, 450})
  if not ok then return end
  current_element = d:get("sorter")[1]
  if not current_element then return end
  local g = groups[current_group]
  local sym = symbolsByGroup[g][current_element]
  if g ~= "" then g = g .. "/" end
  current_symbol = g .. sym
end

----------------------------------------------------------------------

methods = {
  { label = "use symbol", run = use_symbol },
  { label = "use current symbol", run = use_current_symbol },
  { label = "create symbol (in new style sheet)", run = create_symbol },
  { label = "create symbol (in top style sheet)", run = create_symbol },
  { label = "clone symbol", run = use_symbol },
  { label = "select current symbol", run = select_current_symbol },
  { label = "show symbols", run = show_symbols },
  { label = "create gradient (in new style sheet)", run = create_gradient },
  { label = "create gradient (in top style sheet)", run = create_gradient },
}

----------------------------------------------------------------------
