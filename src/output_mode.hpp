#pragma once
namespace clipcore {
enum class OutputMode : int { Automatic=0, Manual=1, Disabled=2 };
inline OutputMode output_mode(int value){
    switch(value){
    case 1:return OutputMode::Manual;
    case 2:return OutputMode::Disabled;
    default:return OutputMode::Automatic;
    }
}
inline bool follows_obs(OutputMode mode){return mode==OutputMode::Automatic;}
inline bool manual_controls(OutputMode mode){return mode==OutputMode::Manual;}
}
