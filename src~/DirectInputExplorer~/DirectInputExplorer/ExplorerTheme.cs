using System.Drawing;
using System.Windows.Forms;

namespace DirectInputExplorer
{
    /// <summary>
    /// Light Fluent 2 colors. Hex values are the grey, blue, green, orange, and cranberry ramps in
    /// microsoft/fluentui packages/tokens/src/global/colors.ts. Roles follow the light-mode alias tokens
    /// published at fluent2.microsoft.design/color-tokens (background 1, foreground 1 and 2, stroke 1).
    /// .NET 5 WinForms has no Application.SetColorMode; that API arrived in .NET 9.
    /// </summary>
    static class ExplorerTheme
    {
        public static readonly Color Page = Color.FromArgb(0xF5, 0xF5, 0xF5);          // grey 96, neutral background 3
        public static readonly Color Card = Color.White;                                 // neutral background 1
        public static readonly Color Text = Color.FromArgb(0x24, 0x24, 0x24);            // grey 14, neutral foreground 1
        public static readonly Color Muted = Color.FromArgb(0x42, 0x42, 0x42);           // grey 26, neutral foreground 2
        public static readonly Color Stroke = Color.FromArgb(0xD1, 0xD1, 0xD1);          // grey 82, neutral stroke 1
        public static readonly Color Brand = Color.FromArgb(0x00, 0x78, 0xD4);           // blue primary
        public static readonly Color BrandDisabled = Color.FromArgb(0xF0, 0xF0, 0xF0);   // grey 94
        public static readonly Color Danger = Color.FromArgb(0xC5, 0x0F, 0x1F);          // cranberry primary
        public static readonly Color DangerText = Color.FromArgb(0xB1, 0x0E, 0x1C);      // cranberry shade 10
        public static readonly Color Success = Color.FromArgb(0x10, 0x7C, 0x10);         // green primary
        public static readonly Color SuccessText = Color.FromArgb(0x0E, 0x70, 0x0E);     // green shade 10
        public static readonly Color SuccessBack = Color.FromArgb(0xF1, 0xFA, 0xF1);     // green tint 60
        public static readonly Color Warning = Color.FromArgb(0xBC, 0x4B, 0x09);         // orange shade 20
        public static readonly Color WarningBack = Color.FromArgb(0xFF, 0xF9, 0xF5);     // orange tint 60
        public static readonly Color WarningText = Color.FromArgb(0x8A, 0x37, 0x07);     // orange shade 30
        public static readonly Color NeutralBack = Color.FromArgb(0xF5, 0xF5, 0xF5);     // grey 96
        public static readonly Color NeutralAccent = Color.FromArgb(0x61, 0x61, 0x61);   // grey 38
        public static readonly Color LessonBack = Color.FromArgb(0xF3, 0xF9, 0xFD);      // blue tint 60
        public static readonly Color LessonText = Color.FromArgb(0x00, 0x4E, 0x8C);      // royal blue primary
        public static readonly Color ChartBack = Color.FromArgb(0x29, 0x29, 0x29);       // grey 16
        public static readonly Color ChartText = Color.FromArgb(0xF5, 0xF5, 0xF5);       // grey 96
        public static readonly Color ChartDim = Color.FromArgb(0xAD, 0xAD, 0xAD);        // grey 68
        public static readonly Color ChartGrid = Color.FromArgb(0x3D, 0x3D, 0x3D);       // grey 24
        public static readonly Color ChartZero = Color.FromArgb(0xB3, 0xB3, 0xB3);       // grey 70
        public static readonly Color Positive = Color.FromArgb(0x00, 0x78, 0xD4);        // blue primary
        public static readonly Color Negative = Color.FromArgb(0xC5, 0x0F, 0x1F);        // cranberry primary
        public static readonly Color Playhead = Color.FromArgb(0xEA, 0xA3, 0x00);        // marigold primary
        public static readonly Color PlayheadRow = Color.FromArgb(0xFC, 0xEF, 0xD3);     // marigold tint 50

        public static readonly Font Ui = new Font("Segoe UI", 9f);
        public static readonly Font UiTitle = new Font("Segoe UI", 12f, FontStyle.Bold);
        public static readonly Font UiEmphasis = new Font("Segoe UI", 11f, FontStyle.Bold);
        public static readonly Font Mono = new Font("Consolas", 9f);

        public static void StylePrimary(Button button)
        {
            button.FlatStyle = FlatStyle.Flat;
            button.FlatAppearance.BorderSize = 0;
            button.Cursor = Cursors.Hand;
            ApplyPrimaryColors(button);
            button.EnabledChanged += (s, e) => ApplyPrimaryColors(button);
        }

        public static void StyleDanger(Button button)
        {
            button.FlatStyle = FlatStyle.Flat;
            button.FlatAppearance.BorderSize = 0;
            button.BackColor = Danger;
            button.ForeColor = Color.White;
            button.Cursor = Cursors.Hand;
        }

        public static void StyleSecondary(Button button)
        {
            button.FlatStyle = FlatStyle.Flat;
            button.BackColor = Card;
            button.ForeColor = Text;
            button.FlatAppearance.BorderColor = Stroke;
            button.FlatAppearance.BorderSize = 1;
            button.Cursor = Cursors.Hand;
        }

        private static void ApplyPrimaryColors(Button button)
        {
            button.BackColor = button.Enabled ? Brand : BrandDisabled;
            button.ForeColor = button.Enabled ? Color.White : Muted;
        }
    }
}
