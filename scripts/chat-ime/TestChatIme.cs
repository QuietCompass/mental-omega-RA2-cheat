// Exercises the shipped managed UI stack without starting the client or joining a room.
using System;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Serialization;
using System.Windows.Forms;
using ClientGUI;
using Microsoft.Xna.Framework;
using Microsoft.Xna.Framework.Graphics;
using Rampastring.XNAUI;
using Rampastring.XNAUI.XNAControls;
using Key = Microsoft.Xna.Framework.Input.Keys;

static class ChatInputTest
{
    [System.Runtime.InteropServices.DllImport("imm32.dll")]
    static extern IntPtr ImmAssociateContext(IntPtr window, IntPtr context);
    [System.Runtime.InteropServices.DllImport("imm32.dll")]
    static extern IntPtr ImmGetContext(IntPtr window);
    [System.Runtime.InteropServices.DllImport("imm32.dll")]
    static extern bool ImmReleaseContext(IntPtr window, IntPtr context);

    const BindingFlags All = BindingFlags.Static | BindingFlags.Instance |
        BindingFlags.Public | BindingFlags.NonPublic;
    static readonly Type Adapter = typeof(XNAChatTextBox).Assembly.GetType("ClientGUI.ChatIme", true);
    static object Active { get { return Adapter.GetField("active", All).GetValue(null); } }

    static void Check(bool pass, string message)
    {
        if (!pass) throw new Exception(message);
        Console.WriteLine("OK " + message);
    }

    static void Field(object obj, string name, object value)
    {
        for (Type t = obj.GetType(); t != null; t = t.BaseType)
        {
            FieldInfo f = t.GetField(name, All);
            if (f != null) { f.SetValue(obj, value); return; }
        }
        throw new MissingFieldException(name);
    }

    static void InstallFont()
    {
        var chars = new List<char>(" ?AB中文大厅房间测试，。");
        chars.Sort();
        var rects = chars.ConvertAll(c => new Rectangle(0, 0, 8, 16));
        var kern = chars.ConvertAll(c => new Vector3(0, 8, 0));
        var font = new SpriteFont(null, rects, rects, chars, 16, 0, kern, '?');
        typeof(Renderer).GetField("fonts", All).SetValue(null, new List<SpriteFont> { font });
    }

    static XNAChatTextBox Box(WindowManager manager, GameWindow window)
    {
        var box = new XNAChatTextBox(manager);
        Field(box, "parent", new XNAChatTextBox(manager));
        Field(box, "_width", 450);
        Field(box, "_height", 22);
        box.MaximumTextLength = 40;
        box.Text = "";
        var input = typeof(XNATextBox).GetMethod("Window_TextInput", All);
        window.TextInput += (EventHandler<TextInputEventArgs>)Delegate.CreateDelegate(
            typeof(EventHandler<TextInputEventArgs>), box, input);
        return box;
    }

    static void Commit(string text)
    {
        Adapter.GetMethod("Commit", All).Invoke(Active, new object[] { text });
    }

    static void MessageToBox(int id, int key)
    {
        var handle = ((NativeWindow)Active).Handle;
        var message = Message.Create(handle, id, (IntPtr)key, IntPtr.Zero);
        Adapter.GetMethod("WndProc", All).Invoke(Active, new object[] { message });
    }

    static void Press(XNAChatTextBox box, Key key)
    {
        typeof(XNAChatTextBox).GetMethod("HandleKeyPress", All).Invoke(box, new object[] { key });
    }

    static void Exercise(Form form)
    {
        foreach (MethodInfo method in Adapter.GetMethods(All | BindingFlags.DeclaredOnly))
            if (method.GetMethodBody() != null) RuntimeHelpers.PrepareMethod(method.MethodHandle);
        var update = typeof(XNAChatTextBox).GetMethod("Update", All | BindingFlags.DeclaredOnly);
        RuntimeHelpers.PrepareMethod(update.MethodHandle);
        Check(update.GetBaseDefinition().DeclaringType != typeof(XNAChatTextBox), "held key update override");
        InstallFont();
        // Use a non-visible form, a synthetic font and the actual MonoGame KeyPress route.
        var manager = (WindowManager)FormatterServices.GetUninitializedObject(typeof(WindowManager));
        var platform = FormatterServices.GetUninitializedObject(typeof(WindowManager).Assembly
            .GetType("Rampastring.XNAUI.PlatformSpecific.WindowsGameWindowManager", true));
        Field(platform, "gameForm", form);
        Field(manager, "gameWindowManager", platform);
        Field(manager, "<HasFocus>k__BackingField", true);
        Field(manager, "<ScaleRatio>k__BackingField", 1.5);
        var window = (GameWindow)FormatterServices.GetUninitializedObject(typeof(GameWindow).Assembly
            .GetType("MonoGame.Framework.WinFormsGameWindow", true));
        form.KeyPress += (KeyPressEventHandler)Delegate.CreateDelegate(typeof(KeyPressEventHandler),
            window, window.GetType().GetMethod("OnKeyPress", All));
        var lobby = Box(manager, window);
        var room = Box(manager, window);
        int enter = 0;
        lobby.EnterPressed += delegate { enter++; };
        // Simulate the framework detaching IME from the game form.
        var original = ImmAssociateContext(form.Handle, IntPtr.Zero);
        manager.SelectedControl = lobby;
        IntPtr context = ImmGetContext(form.Handle);
        Check(context != IntPtr.Zero, "IME context available on focused chat");
        ImmReleaseContext(form.Handle, context);
        Check(Active != null && ((NativeWindow)Active).Handle == form.Handle, "chat focus attached");
        Commit("大厅中文");
        Check(lobby.Text == "大厅中文" && room.Text == "", "Unicode delivered once to lobby only");
        MessageToBox(0x10d, 0);
        Press(lobby, Key.Enter);
        Press(lobby, Key.Back);
        Check(enter == 0 && lobby.Text == "大厅中文", "composition consumes Enter and Backspace");
        MessageToBox(0x10e, 0);
        Field(Active, "waitForEnterUp", true);
        Press(lobby, Key.Enter);
        Check(enter == 0, "held confirmation cannot submit");
        MessageToBox(0x101, 13);
        Press(lobby, Key.Enter);
        Check(enter == 1, "next Enter reaches existing local event");
        manager.SelectedControl = room;
        room.Text = "AB";
        room.InputPosition = 1;
        Commit("房间，\r\n");
        Check(room.Text == "A房间，B" && room.InputPosition == 4, "caret insertion and control filtering");
        room.MaximumTextLength = 6;
        Commit("中文");
        Check(room.Text == "A房间，中B", "honors remaining capacity and suffix");
        room.MaximumTextLength = 40;
        Field(manager, "<HasFocus>k__BackingField", false);
        Commit("测试");
        Check(room.Text == "A房间，中B", "background window receives nothing");
        Field(manager, "<HasFocus>k__BackingField", true);
        manager.SelectedControl = null;
        Check(Active == null, "selection loss detaches");
        Check(ImmGetContext(form.Handle) == IntPtr.Zero, "previous IME state restored");
        ImmAssociateContext(form.Handle, original);
        manager.SelectedControl = lobby;
        Check(Active != null, "chat refocus");
    }

    [STAThread]
    static int Main()
    {
        try
        {
            using (var form = new Form()) { var unused = form.Handle; Exercise(form); }
            Check(Active == null, "form disposal detaches");
            return 0;
        }
        catch (Exception e) { Console.Error.WriteLine(e); return 1; }
    }
}
