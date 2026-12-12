#pragma once

// =============================================================================
// SJAM Audio preset bar (shared by every SJAM plugin; keep the copies identical)
//
//   [ < ]  [ preset list            v ]  [ > ]  [ ... ]
//
//   - The list holds your presets (and any built-in ones the plugin has).
//   - < and > step through the list.
//   - The ... menu has Save (update the selected preset), Save As..., Delete,
//     Show presets folder and Refresh.
//
// Presets are plain files in   Music / SJAM Audio / Presets / <plugin name> /
// with the ending .sjampreset, so they're shared by every host on the Mac
// (SuperRack, Luna, Stage Perfect...), can be copied to another Mac, and could
// later be shared as a community library. Dropping a preset file into that
// folder makes it appear in the list within a couple of seconds.
//
// A preset is the plugin's full saved state (exactly what the host stores in a
// session), so it works for every plugin without per-plugin code.
// =============================================================================

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>

namespace sjam
{
    class PresetBar : public juce::Component, private juce::Timer
    {
    public:
        static constexpr const char* fileEnding = ".sjampreset";

        /** pluginName: the folder name used under Music/SJAM Audio/Presets (e.g. "The Band Saw"). */
        PresetBar (juce::AudioProcessor& p, const juce::String& pluginName)
            : proc (p), plugin (pluginName)
        {
            for (auto* b : { &prev, &next, &menu })
            {
                addAndMakeVisible (b);
                b->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff1a1b1e));
                b->setColour (juce::TextButton::textColourOffId, juce::Colour (0xffd8d6d0));
            }
            prev.setTooltip ("Previous preset");
            next.setTooltip ("Next preset");
            menu.setTooltip ("Save, Save As, Delete, Show presets folder");

            addAndMakeVisible (list);
            list.setTextWhenNothingSelected ("Presets");
            list.setTextWhenNoChoicesAvailable ("No presets yet: use ... > Save As");
            list.setTooltip ("Your presets for " + plugin + ". They're stored in Music/SJAM Audio/Presets/" + plugin);
            list.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff1a1b1e));
            list.setColour (juce::ComboBox::textColourId, juce::Colour (0xffd8d6d0));
            list.setColour (juce::ComboBox::outlineColourId, juce::Colour (0xff34373d));
            list.setColour (juce::ComboBox::arrowColourId, juce::Colour (0xff9a9ca3));
            list.onChange = [this] { choose (list.getSelectedId()); };

            prev.onClick = [this] { step (-1); };
            next.onClick = [this] { step (+1); };
            menu.onClick = [this] { showMenu(); };

            refresh();
            startTimer (2000);
        }

        ~PresetBar() override { stopTimer(); }

        void resized() override
        {
            auto r = getLocalBounds();
            const int b = juce::jmin (26, r.getHeight() + 4);
            menu.setBounds (r.removeFromRight (b + 4));
            r.removeFromRight (3);
            next.setBounds (r.removeFromRight (b));
            r.removeFromRight (3);
            prev.setBounds (r.removeFromLeft (b));
            r.removeFromLeft (3);
            list.setBounds (r);
        }

        /** Save the plugin's current settings as a named preset (replaces one of the same name). */
        bool savePreset (const juce::String& name) { return save (name); }

        /** Load a preset file into the plugin. */
        bool loadPreset (const juce::File& file) { return load (file); }

        juce::File folder() const
        {
            return juce::File::getSpecialLocation (juce::File::userMusicDirectory)
                       .getChildFile ("SJAM Audio").getChildFile ("Presets")
                       .getChildFile (juce::File::createLegalFileName (plugin));
        }

    private:
        // ---------------------------------------------------------------- list
        struct Entry { juce::String name; juce::File file; int program = -1; };   // program >= 0: built-in

        static std::map<const juce::AudioProcessor*, juce::String>& currentNames()
        {
            static std::map<const juce::AudioProcessor*, juce::String> m;   // remembers the selection while the window is closed
            return m;
        }

        juce::String current() const
        {
            auto& m = currentNames();
            auto it = m.find (&proc);
            return it != m.end() ? it->second : juce::String();
        }
        void setCurrent (const juce::String& n) { currentNames()[&proc] = n; }

        juce::Array<juce::File> scan() const
        {
            auto files = folder().findChildFiles (juce::File::findFiles, false, juce::String ("*") + fileEnding);
            std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
                       { return a.getFileNameWithoutExtension().compareNatural (b.getFileNameWithoutExtension()) < 0; });
            return files;
        }

        juce::int64 fingerprint (const juce::Array<juce::File>& files) const
        {
            juce::int64 h = files.size();
            for (auto& f : files)
                h = h * 31 + f.getFileName().hashCode64() + f.getLastModificationTime().toMilliseconds();
            return h;
        }

        void refresh()
        {
            const auto files = scan();
            lastFingerprint = fingerprint (files);

            entries.clear();
            if (proc.getNumPrograms() > 1)
                for (int i = 0; i < proc.getNumPrograms(); ++i)
                    entries.push_back ({ proc.getProgramName (i), {}, i });
            for (auto& f : files)
                entries.push_back ({ f.getFileNameWithoutExtension(), f, -1 });

            list.clear (juce::dontSendNotification);
            bool sectionUser = false;
            for (size_t i = 0; i < entries.size(); ++i)
            {
                if (entries[i].program >= 0 && i == 0)  list.addSectionHeading ("Built-in");
                if (entries[i].program < 0 && ! sectionUser)
                {
                    if (i > 0) list.addSeparator();
                    list.addSectionHeading ("Your presets");
                    sectionUser = true;
                }
                list.addItem (entries[i].name, (int) i + 1);
            }

            const auto cur = current();
            for (size_t i = 0; i < entries.size(); ++i)
                if (entries[i].name == cur && entries[i].program < 0)
                    list.setSelectedId ((int) i + 1, juce::dontSendNotification);
        }

        void timerCallback() override
        {
            // pick up presets added, renamed or deleted outside the plugin (or by another instance)
            if (fingerprint (scan()) != lastFingerprint)
                refresh();
        }

        // ---------------------------------------------------------------- actions
        void choose (int id)
        {
            const int i = id - 1;
            if (i < 0 || i >= (int) entries.size()) return;
            const auto& e = entries[(size_t) i];

            if (e.program >= 0)
            {
                proc.setCurrentProgram (e.program);
                setCurrent ({});
            }
            else if (load (e.file))
            {
                setCurrent (e.name);
            }
        }

        void step (int delta)
        {
            if (entries.empty()) return;
            int i = list.getSelectedId() - 1;
            i = i < 0 ? (delta > 0 ? 0 : (int) entries.size() - 1)
                      : (i + delta + (int) entries.size()) % (int) entries.size();
            list.setSelectedId (i + 1, juce::sendNotificationSync);
        }

        bool load (const juce::File& f)
        {
            auto xml = juce::parseXML (f);
            if (xml == nullptr || ! xml->hasTagName ("SJAMPreset"))
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Preset",
                                                        "\"" + f.getFileNameWithoutExtension() + "\" couldn't be read.");
                return false;
            }

            if (xml->getStringAttribute ("plugin") != plugin)
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Preset",
                                                        "\"" + f.getFileNameWithoutExtension() + "\" is a preset for "
                                                        + xml->getStringAttribute ("plugin") + ", not " + plugin + ".");
                return false;
            }

            juce::MemoryBlock state;
            if (! state.fromBase64Encoding (xml->getAllSubText().trim()) || state.getSize() == 0)
                return false;

            proc.setStateInformation (state.getData(), (int) state.getSize());
            proc.updateHostDisplay();
            return true;
        }

        bool save (const juce::String& name)
        {
            const auto dir = folder();
            if (! dir.createDirectory())
                return false;

            juce::MemoryBlock state;
            proc.getStateInformation (state);

            juce::XmlElement xml ("SJAMPreset");
            xml.setAttribute ("plugin", plugin);
           #ifdef JucePlugin_VersionString
            xml.setAttribute ("version", JucePlugin_VersionString);
           #endif
            xml.setAttribute ("name", name);
            xml.setAttribute ("saved", juce::Time::getCurrentTime().toISO8601 (true));
            xml.addTextElement (state.toBase64Encoding());

            const auto file = dir.getChildFile (juce::File::createLegalFileName (name) + fileEnding);
            if (! xml.writeTo (file))
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Preset",
                                                        "Couldn't save to " + file.getFullPathName());
                return false;
            }

            setCurrent (file.getFileNameWithoutExtension());
            refresh();
            return true;
        }

        void saveAs()
        {
            auto* w = new juce::AlertWindow ("Save preset", "Name for this " + plugin + " preset:",
                                             juce::MessageBoxIconType::NoIcon, this);
            w->addTextEditor ("name", current().isNotEmpty() ? current() : juce::String ("My preset"));
            w->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
            w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

            juce::Component::SafePointer<PresetBar> safe (this);
            w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w] (int result)
            {
                if (safe == nullptr || result != 1) return;
                const auto name = w->getTextEditorContents ("name").trim();
                if (name.isEmpty()) return;

                const auto file = safe->folder().getChildFile (juce::File::createLegalFileName (name) + fileEnding);
                if (file.existsAsFile())
                {
                    juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Replace preset?",
                        "There's already a preset called \"" + name + "\". Replace it with the current settings?",
                        "Replace", "Cancel", safe.getComponent(),
                        juce::ModalCallbackFunction::create ([safe, name] (int ok) { if (safe != nullptr && ok == 1) safe->save (name); }));
                }
                else
                {
                    safe->save (name);
                }
            }), true);
        }

        void saveCurrent()
        {
            const auto cur = current();
            if (cur.isEmpty() || ! folder().getChildFile (cur + fileEnding).existsAsFile())
                saveAs();          // nothing of yours selected: ask for a name
            else
                save (cur);        // update the selected preset with the current settings
        }

        void deleteCurrent()
        {
            const auto cur = current();
            const auto file = folder().getChildFile (cur + fileEnding);
            if (cur.isEmpty() || ! file.existsAsFile()) return;

            juce::Component::SafePointer<PresetBar> safe (this);
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "Delete preset?",
                "Move \"" + cur + "\" to the Bin?", "Delete", "Cancel", this,
                juce::ModalCallbackFunction::create ([safe, file] (int ok)
                {
                    if (safe == nullptr || ok != 1) return;
                    if (! file.moveToTrash()) file.deleteFile();
                    safe->setCurrent ({});
                    safe->refresh();
                }));
        }

        void showMenu()
        {
            const bool haveCurrent = current().isNotEmpty() && folder().getChildFile (current() + fileEnding).existsAsFile();

            juce::PopupMenu m;
            m.addItem (1, haveCurrent ? "Save (update \"" + current() + "\")" : juce::String ("Save..."));
            m.addItem (2, "Save As...");
            m.addSeparator();
            m.addItem (3, haveCurrent ? "Delete \"" + current() + "\"" : juce::String ("Delete"), haveCurrent);
            m.addSeparator();
            m.addItem (4, "Show presets folder");
            m.addItem (5, "Refresh list");

            juce::Component::SafePointer<PresetBar> safe (this);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&menu), [safe] (int r)
            {
                if (safe == nullptr) return;
                switch (r)
                {
                    case 1: safe->saveCurrent(); break;
                    case 2: safe->saveAs(); break;
                    case 3: safe->deleteCurrent(); break;
                    case 4: { auto f = safe->folder(); f.createDirectory(); f.revealToUser(); break; }
                    case 5: safe->refresh(); break;
                    default: break;
                }
            });
        }

        juce::AudioProcessor& proc;
        juce::String plugin;
        juce::TextButton prev { "<" }, next { ">" }, menu { juce::String::fromUTF8 ("\xe2\x80\xa6") };
        juce::ComboBox list;
        std::vector<Entry> entries;
        juce::int64 lastFingerprint = 0;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PresetBar)
    };
}
