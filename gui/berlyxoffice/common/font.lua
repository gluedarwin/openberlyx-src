-- font.lua - tiny 5x7 bitmap alphabet drawn into an RGBA image.
-- Used to render slide frames for Neshoon's MJPEG/MP4 export and small
-- previews where the OS GUI text renderer cannot reach. Letters are drawn in
-- a fixed width; lowercase is shown as uppercase (documented gap).
local image = require('image')
local M = {}

-- 5 columns per glyph, bit 0 = top row.
local G = {
  [' '] = {0, 0, 0, 0, 0}, ['!'] = {0, 0, 0x5F, 0, 0}, ['"'] = {0, 7, 0, 7, 0},
  ['#'] = {0x14, 0x7F, 0x14, 0x7F, 0x14}, ['$'] = {0x24, 0x2A, 0x7F, 0x2A, 0x12},
  ['%'] = {0x23, 0x13, 8, 0x64, 0x62}, ['&'] = {0x36, 0x49, 0x55, 0x22, 0x50},
  ["'"] = {0, 5, 3, 0, 0}, ['('] = {0, 0x1C, 0x22, 0x41, 0}, [')'] = {0, 0x41, 0x22, 0x1C, 0},
  ['*'] = {0x14, 8, 0x3E, 8, 0x14}, ['+'] = {8, 8, 0x3E, 8, 8}, [','] = {0, 0x50, 0x30, 0, 0},
  ['-'] = {8, 8, 8, 8, 8}, ['.'] = {0, 0x60, 0x60, 0, 0}, ['/'] = {0x20, 0x10, 8, 4, 2},
  ['0'] = {0x3E, 0x51, 0x49, 0x45, 0x3E}, ['1'] = {0, 0x42, 0x7F, 0x40, 0},
  ['2'] = {0x42, 0x61, 0x51, 0x49, 0x46}, ['3'] = {0x21, 0x41, 0x45, 0x4B, 0x31},
  ['4'] = {0x18, 0x14, 0x12, 0x7F, 0x10}, ['5'] = {0x27, 0x45, 0x45, 0x45, 0x39},
  ['6'] = {0x3C, 0x4A, 0x49, 0x49, 0x30}, ['7'] = {1, 0x71, 9, 5, 3},
  ['8'] = {0x36, 0x49, 0x49, 0x49, 0x36}, ['9'] = {6, 0x49, 0x49, 0x29, 0x1E},
  [':'] = {0, 0x36, 0x36, 0, 0}, [';'] = {0, 0x56, 0x36, 0, 0}, ['<'] = {8, 0x14, 0x22, 0x41, 0},
  ['='] = {0x14, 0x14, 0x14, 0x14, 0x14}, ['>'] = {0, 0x41, 0x22, 0x14, 8},
  ['?'] = {2, 1, 0x51, 9, 6}, ['@'] = {0x32, 0x49, 0x79, 0x41, 0x3E},
  ['A'] = {0x7E, 0x11, 0x11, 0x11, 0x7E}, ['B'] = {0x7F, 0x49, 0x49, 0x49, 0x36},
  ['C'] = {0x3E, 0x41, 0x41, 0x41, 0x22}, ['D'] = {0x7F, 0x41, 0x41, 0x22, 0x1C},
  ['E'] = {0x7F, 0x49, 0x49, 0x49, 0x41}, ['F'] = {0x7F, 9, 9, 9, 1},
  ['G'] = {0x3E, 0x41, 0x49, 0x49, 0x7A}, ['H'] = {0x7F, 8, 8, 8, 0x7F},
  ['I'] = {0, 0x41, 0x7F, 0x41, 0}, ['J'] = {0x20, 0x40, 0x41, 0x3F, 1},
  ['K'] = {0x7F, 8, 0x14, 0x22, 0x41}, ['L'] = {0x7F, 0x40, 0x40, 0x40, 0x40},
  ['M'] = {0x7F, 2, 0x0C, 2, 0x7F}, ['N'] = {0x7F, 4, 8, 0x10, 0x7F},
  ['O'] = {0x3E, 0x41, 0x41, 0x41, 0x3E}, ['P'] = {0x7F, 9, 9, 9, 6},
  ['Q'] = {0x3E, 0x41, 0x51, 0x21, 0x5E}, ['R'] = {0x7F, 9, 0x19, 0x29, 0x46},
  ['S'] = {0x46, 0x49, 0x49, 0x49, 0x31}, ['T'] = {1, 1, 0x7F, 1, 1},
  ['U'] = {0x3F, 0x40, 0x40, 0x40, 0x3F}, ['V'] = {0x1F, 0x20, 0x40, 0x20, 0x1F},
  ['W'] = {0x3F, 0x40, 0x38, 0x40, 0x3F}, ['X'] = {0x63, 0x14, 8, 0x14, 0x63},
  ['Y'] = {7, 8, 0x70, 8, 7}, ['Z'] = {0x61, 0x51, 0x49, 0x45, 0x43},
  ['['] = {0, 0x7F, 0x41, 0x41, 0}, ['\\'] = {2, 4, 8, 0x10, 0x20}, [']'] = {0, 0x41, 0x41, 0x7F, 0},
  ['^'] = {4, 2, 1, 2, 4}, ['_'] = {0x40, 0x40, 0x40, 0x40, 0x40}, ['`'] = {0, 1, 2, 4, 0},
  ['{'] = {0, 8, 0x36, 0x41, 0}, ['|'] = {0, 0, 0x7F, 0, 0}, ['}'] = {0, 0x41, 0x36, 8, 0},
  ['~'] = {8, 4, 8, 0x10, 8},
}

function M.char_width(scale) return 6 * (scale or 1) end
function M.text_width(text, scale) return #tostring(text or '') * 6 * (scale or 1) end
function M.text_height(scale) return 7 * (scale or 1) end

function M.draw_text(img, x, y, text, scale, r, g, b, a)
  scale = scale or 2
  x, y = math.floor(x), math.floor(y)
  local cx = x
  for i = 1, #text do
    local ch = text:sub(i, i)
    if ch == '\n' then
      cx = x
      y = y + 9 * scale
    else
      local up = ch:upper()
      local gl = G[up] or G['?']
      for col = 0, 4 do
        local bits = gl[col + 1]
        for row = 0, 6 do
          if bits % 2 ^ (row + 1) >= 2 ^ row then
            for sy = 0, scale - 1 do
              for sx = 0, scale - 1 do
                image.blend(img, cx + col * scale + sx, y + row * scale + sy, r, g, b, a or 255)
              end
            end
          end
        end
      end
      cx = cx + 6 * scale
    end
  end
end

-- Word wrap helper: returns list of lines that fit maxpixels width.
function M.wrap(text, scale, maxpixels)
  local maxchars = math.max(4, math.floor(maxpixels / (6 * (scale or 1))))
  local lines = {}
  for para in (tostring(text or '') .. '\n'):gmatch('([^\n]*)\n') do
    local cur = ''
    for word in para:gmatch('%S+') do
      if cur == '' then cur = word
      elseif #cur + 1 + #word <= maxchars then cur = cur .. ' ' .. word
      else lines[#lines + 1] = cur; cur = word end
    end
    lines[#lines + 1] = cur
  end
  return lines
end

function M.fill_rect(img, x, y, w, h, r, g, b, a)
  for yy = y, y + h - 1 do
    for xx = x, x + w - 1 do image.blend(img, xx, yy, r, g, b, a or 255) end
  end
end
return M
