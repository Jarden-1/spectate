import QtQuick
import QtQuick.Controls
import "../controls"

SpectateSettingsPicker {
    id: limitPicker
    required property bool live
    required property int roomCount
    required property int roomLimit
    required property int selectedLimit
    required property bool canChange
    signal limitRequested(int limit)
    quiet: live
    displayText: live ? "成员 " + limitPicker.roomCount + " / " + limitPicker.roomLimit : currentText
    implicitWidth: Math.ceil(limitText.advanceWidth) + leftPadding + rightPadding + 2
    minimumMenuWidth: live ? Math.ceil(optionText.advanceWidth) + 42 : 0
    Accessible.name: live ? "成员 " + limitPicker.roomCount + " 人，调整房间人数上限，当前 " + limitPicker.roomLimit + " 人（含房主）"
                          : "房间人数上限（含房主）"
    enabled: canChange
    choices: [{ id: "1", name: "上限 1 人" }, { id: "2", name: "上限 2 人" },
              { id: "3", name: "上限 3 人" }, { id: "4", name: "上限 4 人" }]
    defaultChoice: "4"
    selected: String(selectedLimit)
    TextMetrics { id: limitText; text: limitPicker.live ? limitPicker.displayText : "上限 4 人"; font: limitPicker.font }
    TextMetrics { id: optionText; text: "上限 4 人"; font: limitPicker.font }
    onChosen: id => limitPicker.limitRequested(Number(id))
}
