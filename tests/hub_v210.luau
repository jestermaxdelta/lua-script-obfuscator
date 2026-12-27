--!strict
local Hub = {}

export type Button = {
    Text: string,
    Activate: (Button) -> (boolean, string),
}

local function caption(label: string, enabled: boolean): string
    local state = if enabled then "On" else "Off"
    return `{label} [{state}]`
end

function Hub.newToggle(label: string, initial: boolean, onChanged: (boolean) -> ()): Button
    local enabled = initial
    local button = { Text = caption(label, enabled) }

    function button:Activate(): (boolean, string)
        enabled = not enabled
        self.Text = caption(label, enabled)
        onChanged(enabled)
        return enabled, self.Text
    end

    return button
end

-- Each button stands in for a TextButton and its Activated connection.
local function demo()
    local buttons: { Button } = {}
    local changes: { string } = {}

    local function addSetting(label: string, initial: boolean)
        local button = Hub.newToggle(label, initial, function(enabled)
            table.insert(changes, `{label}={enabled}`)
        end)
        table.insert(buttons, button)
    end

    addSetting("Captions", false)
    addSetting("Menu sounds", true)
    assert(buttons[1].Text == "Captions [Off]" and #changes == 0)

    local clicks = { 1, 2, 1 }
    local expected = { "Captions [On]", "Menu sounds [Off]", "Captions [Off]" }
    for step, index in clicks do
        local button = buttons[index]
        local enabled, text = button:Activate()
        assert(enabled == (step == 1) and text == expected[step] and button.Text == text)
        print(`{step}. {text}`)
    end

    assert(table.concat(changes, ", ") == "Captions=true, Menu sounds=false, Captions=false")
end

demo()
return Hub
