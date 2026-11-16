// Use the panel's saved bindings, but dispatch from this window's messages.
// No global key polling or desktop input is needed for the native mini-game.
namespace playkeys {
inline bool matches(unsigned binding,unsigned key,unsigned modifiers){return (binding&PK_ENABLED) && (binding&255u)==key && (binding&0x700u)==modifiers;}
inline int actionFor(const unsigned* bindings,unsigned key,unsigned modifiers){for(int i=0;i<4;++i)if(matches(bindings[i],key,modifiers))return i;return -1;}
inline int action(unsigned key,unsigned modifiers){unsigned bindings[4];for(int i=0;i<4;++i)bindings[i]=par_shortcut(i);return actionFor(bindings,key,modifiers);}
inline bool flightMatches(unsigned binding,unsigned key){return (binding&PK_ENABLED) && (binding&255u)==key;}
inline std::string name(unsigned action){unsigned binding=par_shortcut(int(action));if(!(binding&PK_ENABLED))return "";unsigned vk=binding&255;char text[24];
    if(vk==VK_SPACE)strcpy(text,"Space");else if(vk==VK_SHIFT)strcpy(text,"Shift");else if(vk==VK_CONTROL)strcpy(text,"Ctrl");else if(vk==VK_MENU)strcpy(text,"Alt");
    else if(vk>=VK_F1 && vk<=VK_F24)sprintf(text,"F%u",vk-VK_F1+1);else if((vk>='A' && vk<='Z') || (vk>='0' && vk<='9'))sprintf(text,"%c",char(vk));else sprintf(text,"KEY%u",vk);
    return std::string(binding&0x200?"CTRL+":"")+(binding&0x100?"ALT+":"")+(binding&0x400?"SHIFT+":"")+text;
}
}
