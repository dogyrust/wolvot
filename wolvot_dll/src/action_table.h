#pragma once
// ============================================================
// action_table.h — Port of your_act.py LookupAction
// ============================================================

namespace wolvot {

class ActionTable {
public:
    ActionTable();

    int get_num_actions() const { return num_actions_; }

    // Get the 8-float action for a given index
    const float* get_action(int index) const;

private:
    static constexpr int MAX_ACTIONS = 256;
    float table_[MAX_ACTIONS][8];
    int num_actions_ = 0;
};

} // namespace wolvot
