// Local DirectX lobby adapter. Installed only on the stock XNAChatTextBox.
using System;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using Rampastring.XNAUI;
using Rampastring.XNAUI.XNAControls;

namespace ClientGUI
{
    internal sealed class ChatIme : NativeWindow
    {
        const int Start = 0x10d, End = 0x10e, Composition = 0x10f;
        const int ResultStr = 0x800, CompStr = 8, CharMsg = 0x102;
        const int KillFocus = 8, SetFocus = 7, KeyDown = 0x100, KeyUp = 0x101, ChangeLanguage = 0x51;
        const int Enter = 13;
        const int DefaultContext = 0x10, CandidatePos = 0x40, Point = 2;

        [DllImport("imm32.dll")] static extern IntPtr ImmGetContext(IntPtr window);
        [DllImport("imm32.dll")] static extern bool ImmReleaseContext(IntPtr window, IntPtr context);
        [DllImport("imm32.dll")] static extern bool ImmAssociateContextEx(IntPtr window, IntPtr context, int flags);
        [DllImport("imm32.dll")] static extern IntPtr ImmAssociateContext(IntPtr window, IntPtr context);
        [DllImport("imm32.dll")] static extern bool ImmSetCompositionWindow(IntPtr context, int[] position);
        [DllImport("imm32.dll")] static extern bool ImmSetCandidateWindow(IntPtr context, int[] position);
        [DllImport("imm32.dll", ExactSpelling = true)]
        static extern int ImmGetCompositionStringW(IntPtr context, int flag, [Out] byte[] buffer, int size);

        static ChatIme active;
        readonly XNATextBox box;
        bool composing, waitForEnterUp, restoredContext;

        ChatIme(XNATextBox owner) { box = owner; }

        internal static void Attach(XNATextBox owner)
        {
            owner.SelectedChanged += OnSelection;
        }

        static void OnSelection(object sender, EventArgs e)
        {
            XNATextBox next = (XNATextBox)sender;
            // The manager raises the new control's event before the old one.
            if (next.WindowManager.SelectedControl != next)
            {
                if (active != null && active.box == next) active.Detach();
                return;
            }
            IntPtr handle = next.WindowManager.GetWindowHandle();
            if (active != null && active.box == next && active.Handle == handle) return;
            if (active != null) active.Detach();
            if (handle == IntPtr.Zero || Control.FromHandle(handle) == null) return;
            ChatIme focus = new ChatIme(next);
            focus.AssignHandle(handle);
            active = focus;
            focus.EnableContext();
        }

        void Detach()
        {
            active = null;
            if (Handle == IntPtr.Zero) return;
            if (restoredContext) ImmAssociateContext(Handle, IntPtr.Zero);
            ReleaseHandle();
        }

        protected override void OnHandleChange()
        {
            if (Handle == IntPtr.Zero && active == this) active = null;
            base.OnHandleChange();
        }

        void EnableContext()
        {
            // Preserve the user's keyboard layout and Chinese / Latin mode.
            IntPtr ctx = ImmGetContext(Handle);
            if (ctx != IntPtr.Zero) ImmReleaseContext(Handle, ctx);
            else if (ImmAssociateContextEx(Handle, IntPtr.Zero, DefaultContext)) restoredContext = true;
        }

        bool Focused()
        {
            return active == this && box.WindowManager.SelectedControl == box &&
                box.WindowManager.HasFocus && box.Enabled && box.Visible &&
                box.Parent != null && box.Parent.Enabled && box.Parent.Visible;
        }

        internal static bool Consume(XNATextBox target, int key)
        {
            ChatIme a = active;
            return a != null && a.box == target && a.Focused() &&
                (a.composing || (a.waitForEnterUp && key == Enter));
        }

        void Position()
        {
            var manager = box.WindowManager;
            var rect = box.GetWindowRectangle();
            string text = box.Text ?? String.Empty;
            int end = Math.Max(0, Math.Min(text.Length, box.InputPosition));
            int start = Math.Max(0, Math.Min(end, box.TextStartPosition));
            float width = end == start ? 0 : Renderer.GetTextDimensions(
                text.Substring(start, end - start), box.FontIndex).X;
            int x = manager.SceneXPosition + (int)((rect.X + Math.Min(rect.Width - 2, width + 3)) * manager.ScaleRatio);
            int y = manager.SceneYPosition + (int)(rect.Y * manager.ScaleRatio);
            int bottom = manager.SceneYPosition + (int)((rect.Y + rect.Height) * manager.ScaleRatio);
            IntPtr ctx = ImmGetContext(Handle);
            if (ctx == IntPtr.Zero) return;
            try
            {
                // COMPOSITIONFORM and CANDIDATEFORM contain 7 and 8 32-bit values.
                ImmSetCompositionWindow(ctx, new int[] { Point, x, y, 0, 0, 0, 0 });
                ImmSetCandidateWindow(ctx, new int[] { 0, CandidatePos, x, bottom, 0, 0, 0, 0 });
            }
            finally { ImmReleaseContext(Handle, ctx); }
        }

        string ReadResult()
        {
            IntPtr ctx = ImmGetContext(Handle);
            if (ctx == IntPtr.Zero) return null;
            try
            {
                int size = ImmGetCompositionStringW(ctx, ResultStr, null, 0);
                if (size <= 0 || (size & 1) != 0 || size > 65536) return null;
                byte[] bytes = new byte[size];
                if (ImmGetCompositionStringW(ctx, ResultStr, bytes, size) != size) return null;
                return System.Text.Encoding.Unicode.GetString(bytes);
            }
            finally { ImmReleaseContext(Handle, ctx); }
        }

        void Commit(string value)
        {
            // Deliver once through WinForms -> MonoGame -> existing HandleCharInput.
            // The client continues to enforce font, caret, limit and text events.
            foreach (char c in value)
            {
                if (!Focused() || box.Text.Length >= box.MaximumTextLength) break;
                if (char.IsControl(c) || char.IsSurrogate(c)) continue;
                Message m = Message.Create(Handle, CharMsg, (IntPtr)(int)c, (IntPtr)1);
                base.WndProc(ref m);
            }
        }

        protected override void WndProc(ref Message m)
        {
            int msg = m.Msg;
            if (msg == KillFocus) composing = waitForEnterUp = false;
            if (m.WParam == (IntPtr)Enter && (msg == KeyUp ||
                (msg == KeyDown && (m.LParam.ToInt64() & (1L << 30)) == 0)))
                waitForEnterUp = false;
            if (msg == SetFocus || msg == ChangeLanguage)
            {
                base.WndProc(ref m);
                if (active == this && Handle != IntPtr.Zero) EnableContext();
                return;
            }
            if ((msg == Start || msg == End || msg == Composition) && Focused())
            {
                if (msg == Start)
                {
                    composing = true;
                    Position();
                }
                else if (msg == End)
                {
                    composing = false;
                    // The game also polls Enter independently of the IME message.
                    waitForEnterUp = Microsoft.Xna.Framework.Input.Keyboard.GetState().IsKeyDown(
                        Microsoft.Xna.Framework.Input.Keys.Enter);
                }
                else
                {
                    int flags = unchecked((int)m.LParam.ToInt64());
                    if ((flags & CompStr) != 0) composing = true;
                    if ((flags & ResultStr) != 0)
                    {
                        string value = ReadResult();
                        if (value != null)
                        {
                            Commit(value);
                            // Do not dispatch the result a second time via DefWindowProc.
                            if ((flags & CompStr) == 0 || active != this)
                            {
                                m.Result = IntPtr.Zero;
                                return;
                            }
                            m.LParam = (IntPtr)(flags & 0xff);
                        }
                    }
                }
            }
            base.WndProc(ref m);
        }
    }
}
