# LuaJIT widgets

Save this program to count.lua in the editor, then enter `gui count.lua` in Terminal.

```lua
local count = 0
local title = ui.label { text = "0", style = ui.title, align = "center" }
local button = ui.button { text = "Add one", primary = true, height = 48 }
button:on("clicked", function()
    count = count + 1
    title.text = tostring(count)
end)
ui.run(ui.column { pad = 32, gap = 16, title, button })
```

Rows divide free width and columns divide free height. Specify width or height on a child for a fixed span. Other children use grow weights. A container accepts gap, pad, bg and radius. Widget methods include on, show, add, remove and focus. Call ui.invalidate() after changing geometry. Configuration events expose ui.width, ui.height, ui.theme and ui.fa.

Use ui.label, ui.button, ui.entry, ui.toggle, ui.slider, ui.progress, ui.icon, ui.space or ui.canvas. For custom drawing use ui.box, ui.text and ui.measure in the canvas render callback. Use clicked, changed, activate, key and pointer callbacks for interaction. Tab moves focus. Enter activates a focused button. Text editing follows UTF-8 code point boundaries and uses the desktop font renderer.

The channel accepts 1,024 drawing commands per frame and 119 UTF-8 bytes per text command. The demo and Store are in gui/demo.lua and gui/store.lua. LuaJIT FFI is disabled. Code must yield to the display through ui.run. Run trusted scripts only.
