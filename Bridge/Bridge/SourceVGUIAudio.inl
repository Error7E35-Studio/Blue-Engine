// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// SDK 只给出声音资源名；文件字节交给原生 Engine 解码/播放。
// SDK supplies a sound resource name; native Engine owns decoding/playback.
namespace UIAudio
{
void Play(const char* filename)
{
    try
    {
        const auto name = BlueSource::SoundFile::ParseName(filename);
        auto& ui = UI();
        if (!ui.uiAudioContext)
        {
            ui.uiAudio = &BlueWorldServiceBinding::Acquire<BlueAudioAPI>("BlueEngine_GetAudioAPI", 1);
            const auto& menus = BlueWorldServiceBinding::Acquire<BlueUIAudioAPI>("BlueEngine_GetUIAudioAPI", 1);
            if (menus.Create(&ui.uiAudioContext) != BlueEntityResult::Ok)
                throw std::runtime_error("Create native menu audio context failed.");
        }
        BlueAudioClipInfo clip{};
        clip.size = sizeof(clip);
        auto result = ui.uiAudio->Find(ui.uiAudioContext, name.key.c_str(), &clip);
        if (result == BlueEntityResult::NotReady)
        {
            CUtlBuffer bytes;
            const auto resource = "sound/" + name.key;
            if (!BlueBridge_GetFileSystem()->ReadFile(resource.c_str(), nullptr, bytes) || bytes.TellPut() <= 0)
                throw std::runtime_error("Missing menu sound: " + resource);
            // UI 声音为非循环播放，不继承世界环境音的循环点。
            // Menu effects are one-shots; do not inherit ambient loop points.
            result = ui.uiAudio->Load(ui.uiAudioContext, name.key.c_str(),
                                     static_cast<const uint8_t*>(bytes.Base()), uint32_t(bytes.TellPut()),
                                     0, 0, UINT64_MAX, &clip);
        }
        if (result != BlueEntityResult::Ok)
            throw std::runtime_error("Decode menu sound failed: " + name.key);
        BlueAudioEmission sound{};
        sound.size = sizeof(sound);
        sound.clip = name.key.c_str();
        sound.volume = sound.pitch = 1;
        result = ui.uiAudio->Emit(ui.uiAudioContext, &sound);
        if (result != BlueEntityResult::Ok)
            throw std::runtime_error("Queue native menu sound failed: " + name.key);
    }
    catch (const std::exception& error)
    {
        // 声音失败必须记录，但不能打断按钮的真实鼠标/命令回调。
        // Report audio failures without interrupting actual button input/command callbacks.
        BlueTier0Binding::Get().WriteText(BlueTier0LogLevel::Warning, "VGUI audio", error.what());
    }
}
}
