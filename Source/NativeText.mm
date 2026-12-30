#import <Cocoa/Cocoa.h>
#include "NativeText.h"
#include <juce_gui_extra/juce_gui_extra.h>

#if JUCE_MAC

#if __has_feature(objc_arc)
 #define EDP_BRIDGE __bridge
 #define EDP_RETAIN(x) (x)
 #define EDP_RELEASE(x)
#else
 #define EDP_BRIDGE
 #define EDP_RETAIN(x) [x retain]
 #define EDP_RELEASE(x) [x release]
#endif

#include <BinaryData.h>
#import <CoreText/CoreText.h>

// Inter (built in) for the Cocoa text fields too: registered with the system for this process, once
static NSFont* interFont (CGFloat size)
{
    static bool registered = []
    {
        CFDataRef data = CFDataCreate (nullptr, (const UInt8*) BinaryData::InterRegular_ttf, BinaryData::InterRegular_ttfSize);
        CGDataProviderRef provider = CGDataProviderCreateWithCFData (data);
        CGFontRef font = CGFontCreateWithDataProvider (provider);
        bool ok = font != nullptr && CTFontManagerRegisterGraphicsFont (font, nullptr);
        if (font != nullptr) CGFontRelease (font);
        CGDataProviderRelease (provider);
        CFRelease (data);
        return ok;
    }();
    juce::ignoreUnused (registered);
    if (NSFont* f = [NSFont fontWithName: @"Inter" size: size]) return f;
    return [NSFont systemFontOfSize: size];      // (if it couldn't be registered)
}

struct NativeTextBox::Impl
{
    explicit Impl (NativeTextBox& o) : owner (o)
    {
        field = [[NSTextField alloc] initWithFrame: NSMakeRect (0, 0, 200, 22)];
        [field setBezeled: NO];
        [field setBordered: NO];
        [field setDrawsBackground: YES];
        [field setBackgroundColor: [NSColor colorWithCalibratedWhite: 0.08 alpha: 1.0]];
        [field setTextColor: [NSColor colorWithCalibratedWhite: 0.88 alpha: 1.0]];
        [field setFont: interFont (14)];
        [field setEditable: YES];
        [field setSelectable: YES];
        [field setFocusRingType: NSFocusRingTypeNone];
        [[field cell] setScrollable: YES];
        [[field cell] setWraps: NO];
        [[field cell] setUsesSingleLineMode: YES];
        view.setView ((EDP_BRIDGE void*) field);
        owner.addAndMakeVisible (view);

        NativeTextBox* box = &owner;
        observer = [[NSNotificationCenter defaultCenter] addObserverForName: NSControlTextDidEndEditingNotification
                                                                     object: field
                                                                      queue: nil
                                                                 usingBlock: ^(NSNotification* n)
        {
            NSNumber* movement = [[n userInfo] objectForKey: @"NSTextMovement"];
            if (movement != nil && [movement integerValue] == NSTextMovementReturn)
                juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<NativeTextBox> (box)]
                {
                    if (sp != nullptr && sp->onReturn) sp->onReturn();
                });
        }];
        EDP_RETAIN (observer);

        // Tab, Shift+Tab and Cmd+Return while typing in this field: caught before the host sees them
        NSTextField* f = field;
        monitor = [NSEvent addLocalMonitorForEventsMatchingMask: NSEventMaskKeyDown handler: ^NSEvent* (NSEvent* ev)
        {
            NSWindow* w = [f window];
            if (w == nil || [ev window] != w) return ev;
            id fr = [w firstResponder];
            if (! ([fr isKindOfClass: [NSTextView class]] && [(NSTextView*) fr delegate] == (id) f)) return ev;   // not typing here
            const unsigned short k = [ev keyCode];
            const NSEventModifierFlags mods = [ev modifierFlags];
            const bool tab = k == 48;
            const bool cmdReturn = (k == 36 || k == 76) && (mods & NSEventModifierFlagCommand) != 0;
            if (! (tab || cmdReturn)) return ev;
            const int dir = tab && (mods & NSEventModifierFlagShift) != 0 ? -1 : 1;
            juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<NativeTextBox> (box), dir]
            {
                if (sp != nullptr && sp->onTab) sp->onTab (dir);
            });
            return nil;
        }];
        EDP_RETAIN (monitor);
    }

    ~Impl()
    {
        if (monitor != nil) { [NSEvent removeMonitor: monitor]; EDP_RELEASE (monitor); }
        [[NSNotificationCenter defaultCenter] removeObserver: observer];
        EDP_RELEASE (observer);
        view.setView (nullptr);
        EDP_RELEASE (field);
    }

    NativeTextBox& owner;
    juce::NSViewComponent view;
    NSTextField* field = nil;
    id observer = nil;
    id monitor = nil;
};

NativeTextBox::NativeTextBox()  { impl = std::make_unique<Impl> (*this); }
NativeTextBox::~NativeTextBox() { impl.reset(); }

juce::String NativeTextBox::getText() const
{
    [impl->field validateEditing];
    NSString* s = [impl->field stringValue];
    return s == nil ? juce::String() : juce::String (juce::CharPointer_UTF8 ([s UTF8String]));
}

void NativeTextBox::setText (const juce::String& t)
{
    [impl->field setStringValue: [NSString stringWithUTF8String: t.toRawUTF8()]];
}

void NativeTextBox::focus() { attemptFocus (25); }

// The field only has a window once the plugin window has shown it, so try again for a moment.
void NativeTextBox::attemptFocus (int triesLeft)
{
    if (NSWindow* w = [impl->field window])
    {
        [w makeFirstResponder: impl->field];
        [impl->field selectText: nil];
        return;
    }
    if (triesLeft > 0)
        juce::Timer::callAfterDelay (40, [sp = juce::Component::SafePointer<NativeTextBox> (this), triesLeft]
        {
            if (sp != nullptr) sp->attemptFocus (triesLeft - 1);
        });
}

void NativeTextBox::resized()                     { impl->view.setBounds (getLocalBounds()); }
juce::TextEditor* NativeTextBox::fallbackEditor() { return nullptr; }

void moveWindowBy (juce::Component& c, int dx)
{
    // the NSWindow the component's view is in (REAPER's FX window, or our own in the standalone app),
    // kept on the screen it's on
    auto* peer = c.getPeer();
    if (peer == nullptr || dx == 0) return;
    NSView* view = (NSView*) peer->getNativeHandle();
    NSWindow* win = [view window];
    if (win == nil) return;
    NSRect f = [win frame];
    f.origin.x += dx;
    if (NSScreen* s = [win screen])
    {
        const NSRect vis = [s visibleFrame];
        f.origin.x = std::max (vis.origin.x, std::min (f.origin.x, vis.origin.x + vis.size.width - f.size.width));
    }
    [win setFrameOrigin: f.origin];
}

#endif
