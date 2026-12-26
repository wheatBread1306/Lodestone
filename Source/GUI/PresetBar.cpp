#include "PresetBar.h"

namespace Gui
{
    namespace
    {
        void tell(const juce::String& message)
        {
            juce::NativeMessageBox::showForOptionsAsync(juce::MessageBoxOptions()
                                                        .withIconType(juce::MessageBoxIconType::WarningIcon)
                                                        .withTitle("Lodestone")
                                                        .withMessage(message)
                                                        .withButton(juce::MessageBoxButtonOptions("OK", 0).withRole(juce::MessageBoxButtonRole::cancel)), nullptr);
        }

        // Item id = index in files + 1
        void addPresets(juce::PopupMenu& menu, const PresetBank& bank, const juce::File& directory,
                        std::vector<juce::File>& files, const int depth)
        {
            const auto current = bank.getCurrent();
            if (depth < 8)
                for (const auto& sub : bank.subfoldersOf(directory))
                {
                    juce::PopupMenu child;
                    addPresets(child, bank, sub, files, depth + 1);
                    const bool filled = child.getNumItems() > 0;
                    menu.addSubMenu(sub.getFileName(), std::move(child), filled, nullptr, current.isAChildOf(sub));
                }
            for (const auto& file : bank.presetsIn(directory))
            {
                files.push_back(file);
                menu.addItem(static_cast<int>(files.size()), file.getFileNameWithoutExtension(), true, file == current);
            }
        }
    }

    PresetBar::PresetBar(PresetBank& b) : bank(b)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        refresh();
        startTimerHz(8);
    }

    void PresetBar::refreshText()
    {
        const auto now = bank.getName() + (bank.isModified() ? " *" : "");
        if (std::exchange(text, now) != now)
            repaint();
    }

    void PresetBar::refresh()
    {
        refreshText();
        const bool now = !bank.allPresets().empty();
        if (std::exchange(canStep, now) != now)
            repaint();
    }

    PresetBar::Part PresetBar::partAt(const int x) const
    {
        return x < getHeight() ? Part::previous : x >= getWidth() - getHeight() ? Part::next : Part::name;
    }

    void PresetBar::setHovered(const Part part)
    {
        if (std::exchange(hovered, part) != part)
            repaint();
    }

    void PresetBar::paint(juce::Graphics& g)
    {
        g.fillAll(background);
        const auto area = getLocalBounds();
        g.setColour(Colours::well);
        fillRounded(g, area.toFloat(), 4.0f * scale);
        const float inset = static_cast<float>(getHeight()) * 0.5f, middle = static_cast<float>(area.getCentreY());
        const float half = 4.5f * scale, reach = 3.5f * scale;
        const auto arrow = [&](const float centre, const bool right, const Part part)
        {
            const auto colour = !canStep ? Colours::track : hovered == part ? Colours::accent : Colours::textDim;
            fillTaper(g, {.left = centre - reach, .right = centre + reach, .centreY = middle,
                          .leftHalf = right ? half : 0.0f, .rightHalf = right ? 0.0f : half}, colour);
        };
        arrow(inset, false, Part::previous);
        arrow(static_cast<float>(getWidth()) - inset, true, Part::next);

        g.setFont(font(16.0f, scale));
        g.setColour(hovered == Part::name ? Colours::accent : Colours::text);
        g.drawText(text, area.reduced(getHeight(), 0), juce::Justification::centred, true);
    }

    void PresetBar::mouseDown(const juce::MouseEvent& e)
    {
        if (!e.mods.isLeftButtonDown())
            return;
        const auto part = partAt(e.x);
        if (part == Part::name)
            showPresetMenu();
        else
        {
            bank.step(part == Part::next ? 1 : -1);
            loaded();
        }
        refresh();
    }

    void PresetBar::showPresetMenu()
    {
        juce::PopupMenu menu;
        std::vector<juce::File> files;
        if (!bank.isFactoryWritten())
            menu.addItem(-1, "Factory presets could not be written", false);
        addPresets(menu, bank, bank.getFolder(), files, 0);
        const int first = static_cast<int>(files.size()) + 1;
        if (!files.empty())
            menu.addSeparator();
        menu.addItem(first, "Save");
        menu.addItem(first + 1, "Save As...");
        menu.addItem(first + 2, "Show Folder");
        menu.addItem(first + 3, "Init");
        showMenu(*this, std::move(menu), scale, getWidth(), [this, files, first](const int id)
        {
            if (id < first)
            {
                if (const auto& file = files[static_cast<size_t>(id - 1)]; !bank.load(file))
                    tell("Could not read \"" + file.getFileName() + "\". The sound was not changed.");
                else
                    loaded();
            }
            else if (id == first)
                save();
            else if (id == first + 1)
                saveAs();
            else if (id == first + 2)
            {
                const auto folder = bank.getFolder();
                if (!folder.createDirectory().wasOk() || !folder.startAsProcess())
                    tell("Could not open the preset folder.");
            }
            else
            {
                bank.loadInit();
                loaded();
            }
            refresh();
        });
    }

    void PresetBar::save()
    {
        if (bank.canOverwriteCurrent())
            write(bank.getCurrent());
        else
            saveAs();
    }

    void PresetBar::saveAs()
    {
        const auto current = bank.getCurrent();
        const auto folder = bank.userFolder();
        const bool useCurrent = bank.canOverwriteCurrent();
        if (!useCurrent && !folder.createDirectory().wasOk())
        {
            tell("Could not create the preset folder.");
            return;
        }
        chooser = std::make_unique<juce::FileChooser>("Save Preset", useCurrent ? current : folder,
                                                      juce::String("*") + PresetBank::extension);
        chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting, [this](const juce::FileChooser& c)
        {
            auto file = c.getResult();
            if (file == juce::File{})
                return;
            if (!file.hasFileExtension(PresetBank::extension))
            {
                file = file.getSiblingFile(file.getFileName() + PresetBank::extension);
                if (file.exists())      // the overwrite prompt was not shown for this name
                {
                    tell("\"" + file.getFileName() + "\" already exists. Nothing was saved.");
                    return;
                }
            }
            write(file);
        });
    }

    void PresetBar::write(const juce::File& file)
    {
        if (bank.isReadOnly(file))
            tell("Presets in Factory cannot be changed. Save to User or another folder.");
        else if (!bank.save(file))
            tell("Could not save \"" + file.getFileName() + "\".");
        refresh();
    }
}
