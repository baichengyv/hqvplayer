#pragma once

namespace xc::core {

// 三级处置级别：画像驱动，决定是直接播放、套用参数还是后台重封装。
enum class Disposition {
    DirectPlay,   // 正常文件：默认参数直接播放
    ParamRemedy,  // 参数可补救：套用预设
    NeedRemux     // 需重封装：先播后修 + 自动切换
};

}  // namespace xc::core
