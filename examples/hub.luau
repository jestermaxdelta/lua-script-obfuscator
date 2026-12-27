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
    local settings: { boolean } = {}

    local function addSetting(label: string, initial: boolean)
        local index = #buttons + 1
        settings[index] = initial
        buttons[index] = Hub.newToggle(label, initial, function(enabled)
            settings[index] = enabled
        end)
    end

    addSetting("Captions", false)
    addSetting("Menu sounds", true)

    local clicks = { 1, 2, 1 }
    for step, index in clicks do
        local button = buttons[index]
        local previous = settings[index]
        local enabled, text = button:Activate()
        assert(settings[index] ~= previous and settings[index] == enabled and button.Text == text)
        print(`{step}. {text}`)
    end
end

demo()
return Hub
