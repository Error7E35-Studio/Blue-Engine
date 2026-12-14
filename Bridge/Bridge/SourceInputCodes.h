// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "inputsystem/ButtonCode.h"
#include "inputsystem/AnalogCode.h"
#include <Windows.h>
#include <array>
#include <string>
#include <vector>
#include <cstdint>

namespace BlueSourceInput
{
    struct Code{ButtonCode_t source;unsigned native;std::string name;};
    inline const std::vector<Code>& Codes()
    {
        static const auto table=[]
        {
            std::vector<Code> rows;
            const auto add=[&](ButtonCode_t code,unsigned native,const char* name){rows.push_back({code,native,name});};
            for(unsigned n=0;n<10;++n){const char name[2]{char('0'+n),0};add(ButtonCode_t(KEY_0+n),'0'+n,name);}
            for(unsigned n=0;n<26;++n){const char name[2]{char('a'+n),0};add(ButtonCode_t(KEY_A+n),'A'+n,name);}
            const char* pad[]{"KP_INS","KP_END","KP_DOWNARROW","KP_PGDN","KP_LEFTARROW","KP_5","KP_RIGHTARROW","KP_HOME","KP_UPARROW","KP_PGUP"};
            for(unsigned n=0;n<10;++n)add(ButtonCode_t(KEY_PAD_0+n),VK_NUMPAD0+n,pad[n]);
            for(unsigned n=0;n<12;++n){auto name=std::string("F")+std::to_string(n+1);add(ButtonCode_t(KEY_F1+n),VK_F1+n,name.c_str());}
#define BLUE_KEY(source,vk,name) add(source,vk,name)
            BLUE_KEY(KEY_PAD_DIVIDE,VK_DIVIDE,"KP_SLASH");BLUE_KEY(KEY_PAD_MULTIPLY,VK_MULTIPLY,"KP_MULTIPLY");
            BLUE_KEY(KEY_PAD_MINUS,VK_SUBTRACT,"KP_MINUS");BLUE_KEY(KEY_PAD_PLUS,VK_ADD,"KP_PLUS");
            BLUE_KEY(KEY_PAD_ENTER,258,"KP_ENTER");BLUE_KEY(KEY_PAD_DECIMAL,VK_DECIMAL,"KP_DEL");
            BLUE_KEY(KEY_LBRACKET,VK_OEM_4,"[");BLUE_KEY(KEY_RBRACKET,VK_OEM_6,"]");BLUE_KEY(KEY_SEMICOLON,VK_OEM_1,";");
            BLUE_KEY(KEY_APOSTROPHE,VK_OEM_7,"'");BLUE_KEY(KEY_BACKQUOTE,VK_OEM_3,"`");BLUE_KEY(KEY_COMMA,VK_OEM_COMMA,",");
            BLUE_KEY(KEY_PERIOD,VK_OEM_PERIOD,".");BLUE_KEY(KEY_SLASH,VK_OEM_2,"/");BLUE_KEY(KEY_BACKSLASH,VK_OEM_5,"\\");
            BLUE_KEY(KEY_MINUS,VK_OEM_MINUS,"-");BLUE_KEY(KEY_EQUAL,VK_OEM_PLUS,"=");
            BLUE_KEY(KEY_ENTER,VK_RETURN,"ENTER");BLUE_KEY(KEY_SPACE,VK_SPACE,"SPACE");BLUE_KEY(KEY_BACKSPACE,VK_BACK,"BACKSPACE");
            BLUE_KEY(KEY_TAB,VK_TAB,"TAB");BLUE_KEY(KEY_CAPSLOCK,VK_CAPITAL,"CAPSLOCK");BLUE_KEY(KEY_NUMLOCK,VK_NUMLOCK,"NUMLOCK");
            BLUE_KEY(KEY_ESCAPE,VK_ESCAPE,"ESCAPE");BLUE_KEY(KEY_SCROLLLOCK,VK_SCROLL,"SCROLLLOCK");
            BLUE_KEY(KEY_INSERT,VK_INSERT,"INS");BLUE_KEY(KEY_DELETE,VK_DELETE,"DEL");BLUE_KEY(KEY_HOME,VK_HOME,"HOME");
            BLUE_KEY(KEY_END,VK_END,"END");BLUE_KEY(KEY_PAGEUP,VK_PRIOR,"PGUP");BLUE_KEY(KEY_PAGEDOWN,VK_NEXT,"PGDN");BLUE_KEY(KEY_BREAK,VK_PAUSE,"PAUSE");
            BLUE_KEY(KEY_LSHIFT,VK_LSHIFT,"SHIFT");BLUE_KEY(KEY_RSHIFT,VK_RSHIFT,"RSHIFT");BLUE_KEY(KEY_LALT,VK_LMENU,"ALT");BLUE_KEY(KEY_RALT,VK_RMENU,"RALT");
            BLUE_KEY(KEY_LCONTROL,VK_LCONTROL,"CTRL");BLUE_KEY(KEY_RCONTROL,VK_RCONTROL,"RCTRL");BLUE_KEY(KEY_LWIN,VK_LWIN,"LWIN");BLUE_KEY(KEY_RWIN,VK_RWIN,"RWIN");BLUE_KEY(KEY_APP,VK_APPS,"APP");
            BLUE_KEY(KEY_UP,VK_UP,"UPARROW");BLUE_KEY(KEY_LEFT,VK_LEFT,"LEFTARROW");BLUE_KEY(KEY_DOWN,VK_DOWN,"DOWNARROW");BLUE_KEY(KEY_RIGHT,VK_RIGHT,"RIGHTARROW");
            BLUE_KEY(KEY_CAPSLOCKTOGGLE,259,"CAPSLOCKTOGGLE");BLUE_KEY(KEY_NUMLOCKTOGGLE,260,"NUMLOCKTOGGLE");BLUE_KEY(KEY_SCROLLLOCKTOGGLE,261,"SCROLLLOCKTOGGLE");
            BLUE_KEY(MOUSE_LEFT,VK_LBUTTON,"MOUSE1");BLUE_KEY(MOUSE_RIGHT,VK_RBUTTON,"MOUSE2");BLUE_KEY(MOUSE_MIDDLE,VK_MBUTTON,"MOUSE3");
            BLUE_KEY(MOUSE_4,VK_XBUTTON1,"MOUSE4");BLUE_KEY(MOUSE_5,VK_XBUTTON2,"MOUSE5");BLUE_KEY(MOUSE_WHEEL_UP,256,"MWHEELUP");BLUE_KEY(MOUSE_WHEEL_DOWN,257,"MWHEELDOWN");
#undef BLUE_KEY
            for(unsigned n=0;n<32;++n){auto name=std::string("JOY")+std::to_string(n+1);add(JOYSTICK_BUTTON(0,n),272+n,name.c_str());}
            const char* pov[]{"POV_UP","POV_RIGHT","POV_DOWN","POV_LEFT"};for(unsigned n=0;n<4;++n)add(JOYSTICK_POV_BUTTON(0,n),304+n,pov[n]);
            const char* axis[]{"X","Y","Z","R","U","V"};
            for(unsigned n=0;n<12;++n){auto name=std::string("JOY_")+axis[n/2]+(n%2?"_NEG":"_POS");add(JOYSTICK_AXIS_BUTTON(0,n),308+n,name.c_str());}
            return rows;
        }();return table;
    }
    inline unsigned Native(ButtonCode_t code)
    {for(const auto& v:Codes())if(v.source==code)return v.native;return UINT32_MAX;}
    inline ButtonCode_t Source(unsigned code)
    {for(const auto& v:Codes())if(v.native==code)return v.source;return BUTTON_CODE_INVALID;}
    inline const char* Name(ButtonCode_t code)
    {for(const auto& v:Codes())if(v.source==code)return v.name.c_str();return "";}
    inline ButtonCode_t Parse(const char* name)
    {if(!name)return BUTTON_CODE_INVALID;for(const auto& v:Codes())if(!_stricmp(v.name.c_str(),name))return v.source;return BUTTON_CODE_INVALID;}
    inline const char* AnalogName(int code)
    {static const char* names[]{"MOUSE_X","MOUSE_Y","MOUSE_XY","MOUSE_WHEEL","X_AXIS","Y_AXIS","Z_AXIS","R_AXIS","U_AXIS","V_AXIS"};return code>=0&&code<10?names[code]:"";}
    inline unsigned Virtual(int key)
    {if(key==VK_SHIFT)return VK_LSHIFT;if(key==VK_CONTROL)return VK_LCONTROL;if(key==VK_MENU)return VK_LMENU;return unsigned(key);}
    inline unsigned Scan(int param)
    {
        const unsigned scan=(unsigned(param)>>16)&255;const bool extended=(unsigned(param)&(1u<<24))!=0;
        if(scan==0x1c&&extended)return 258;
        if(!extended)
        {
            switch(scan){case 0x47:return VK_NUMPAD7;case 0x48:return VK_NUMPAD8;case 0x49:return VK_NUMPAD9;
            case 0x4b:return VK_NUMPAD4;case 0x4c:return VK_NUMPAD5;case 0x4d:return VK_NUMPAD6;
            case 0x4f:return VK_NUMPAD1;case 0x50:return VK_NUMPAD2;case 0x51:return VK_NUMPAD3;
            case 0x52:return VK_NUMPAD0;case 0x53:return VK_DECIMAL;}
        }
        return MapVirtualKeyW(scan|(extended?0xe000u:0u),MAPVK_VSC_TO_VK_EX);
    }
}
