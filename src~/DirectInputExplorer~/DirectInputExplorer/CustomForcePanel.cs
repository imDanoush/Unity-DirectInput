using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Windows.Forms;
using DirectInputManager;

namespace DirectInputExplorer
{
    /// <summary>
    /// Editor for one custom-force channel. The chart shows the samples. The banner says whether the
    /// device accepted GUID_CustomForce or the samples are being played as a constant force.
    /// </summary>
    public sealed class CustomForcePanel : UserControl
    {
        // 38 steps at 40 ms: ease up, buzz, ease across, buzz, ease home. Built by BuildLesson.
        private static readonly int[] Lesson = BuildLesson();
        private const int LessonPeriodUs = 40000;

        private const string IdleTitle = "Not playing";
        private const string IdleBody = "A custom force is a row of forces. Each one is held for the sample period, then the next plays, and the row repeats until you stop it. Positive force is the same direction as a positive constant force.";
        private const string NativeBody = "This device accepted GUID_CustomForce and is playing the buffer itself. The chart is the buffer you sent. The device does not report which sample is current.";

        public event EventHandler<bool> EnableToggled;
        public event EventHandler ApplyRequested;

        private readonly Panel _accent;
        private readonly Label _bannerTitle;
        private readonly Label _bannerBody;
        private readonly CheckBox _enable;
        private readonly Label _status;
        private readonly NumericUpDown _sampleCount;
        private readonly NumericUpDown _samplePeriod;
        private readonly CheckBox _sendOnEdit;
        private readonly Button _apply;
        private readonly Button _playSample;
        private readonly DataGridView _grid;
        private readonly Label _devicePeriod;
        private readonly ForceChart _chart;
        private readonly Color _rowBack;
        private readonly Color _rowSelected;
        private int _rebuildDepth;
        private int _playIndex = -2;
        private bool _silent;
        private string _bannerTitleText = "";
        private string _bannerBodyText = "";

        public CustomForcePanel()
        {
            Dock = DockStyle.Fill;
            BackColor = ExplorerTheme.Page;
            Font = ExplorerTheme.Ui;

            var table = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 5, Padding = new Padding(10, 8, 10, 8) };
            table.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            table.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            table.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            table.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            table.RowStyles.Add(new RowStyle(SizeType.Absolute, 188));
            table.RowStyles.Add(new RowStyle(SizeType.Percent, 100));

            var banner = new TableLayoutPanel { AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink, ColumnCount = 2, Dock = DockStyle.Fill, Margin = new Padding(0, 0, 0, 8) };
            banner.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 6));
            banner.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            _accent = new Panel { Dock = DockStyle.Fill, Margin = new Padding(0) };
            var words = new Panel { AutoSize = true, Dock = DockStyle.Fill, Padding = new Padding(12, 8, 12, 10), Margin = new Padding(0) };
            _bannerTitle = new Label { AutoSize = true, Font = ExplorerTheme.UiTitle, Dock = DockStyle.Top, Margin = new Padding(0, 0, 0, 2) };
            _bannerBody = new Label { AutoSize = true, Dock = DockStyle.Top, MaximumSize = new Size(920, 0), Margin = new Padding(0) };
            words.Controls.Add(_bannerBody);
            words.Controls.Add(_bannerTitle);
            banner.Controls.Add(_accent, 0, 0);
            banner.Controls.Add(words, 1, 0);
            table.Controls.Add(banner, 0, 0);

            var lesson = new TableLayoutPanel
            {
                AutoSize = true,
                AutoSizeMode = AutoSizeMode.GrowAndShrink,
                ColumnCount = 2,
                Dock = DockStyle.Fill,
                BackColor = ExplorerTheme.LessonBack,
                Padding = new Padding(12, 10, 12, 10),
                Margin = new Padding(0, 0, 0, 8),
            };
            lesson.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            lesson.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            Color lessonBack = ExplorerTheme.LessonBack;
            var lessonWords = new Panel { AutoSize = true, Dock = DockStyle.Fill, BackColor = lessonBack, Margin = new Padding(0) };
            lessonWords.Controls.Add(new Label
            {
                AutoSize = true,
                Dock = DockStyle.Top,
                MaximumSize = new Size(760, 0),
                BackColor = lessonBack,
                ForeColor = ExplorerTheme.Text,
                Margin = new Padding(0, 2, 12, 0),
                Text = "Thirty-eight steps, 40 ms each, 1.52 seconds for one loop. The force eases from zero to +8000, buzzes between +8000 and +3000, eases across to -8000, buzzes between -8000 and -3000, then eases back to zero. Positive force is the same direction as a positive constant force. Where that turns the wheel left, the opening of this loop turns it left.",
            });
            lessonWords.Controls.Add(new Label
            {
                AutoSize = true,
                Dock = DockStyle.Top,
                Font = ExplorerTheme.UiEmphasis,
                BackColor = lessonBack,
                ForeColor = ExplorerTheme.LessonText,
                Text = "Ease and buzz",
                Margin = new Padding(0, 0, 0, 2),
            });
            _playSample = new Button
            {
                Text = "Load sample and play",
                AutoSize = true,
                Anchor = AnchorStyles.Right,
                BackColor = ExplorerTheme.Brand,
                ForeColor = Color.White,
                FlatStyle = FlatStyle.Flat,
                Font = new Font(ExplorerTheme.Ui.FontFamily, 10f, FontStyle.Bold),
                Padding = new Padding(16, 10, 16, 10),
                Enabled = false,
                Margin = new Padding(8, 4, 0, 0),
                AccessibleName = "Load the sample sweep and play it",
            };
            _playSample.FlatAppearance.BorderSize = 0;
            ExplorerTheme.StylePrimary(_playSample);
            _playSample.Click += LoadSampleAndPlay;
            lesson.Controls.Add(lessonWords, 0, 0);
            lesson.Controls.Add(_playSample, 1, 0);
            table.Controls.Add(lesson, 0, 1);

            var settings = new FlowLayoutPanel { AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink, WrapContents = true, Dock = DockStyle.Fill, Margin = new Padding(0, 0, 0, 6) };
            _enable = new CheckBox { Text = "Enabled", AutoSize = true, Margin = new Padding(3, 8, 16, 3), AccessibleName = "Custom force enabled" };
            _enable.CheckedChanged += (s, e) => { if (!_silent) EnableToggled?.Invoke(this, _enable.Checked); SetEditingEnabled(_enable.Checked); };
            _sampleCount = new NumericUpDown { Minimum = 1, Maximum = 256, Value = Lesson.Length, Width = 70, Enabled = false, AccessibleName = "Custom force sample count" };
            _sampleCount.ValueChanged += (s, e) => RebuildRows();
            _samplePeriod = new NumericUpDown { Minimum = 0, Maximum = 1000000, Value = LessonPeriodUs, Increment = 1000, Width = 100, Enabled = false, ThousandsSeparator = true, AccessibleName = "Custom force sample period in microseconds" };
            _samplePeriod.ValueChanged += (s, e) => { if (_sendOnEdit.Checked && _enable.Checked && _rebuildDepth == 0) ApplyRequested?.Invoke(this, EventArgs.Empty); };
            _devicePeriod = new Label { Text = "", AutoSize = true, ForeColor = ExplorerTheme.Muted, Margin = new Padding(3, 8, 3, 3) };
            settings.Controls.Add(_enable);
            settings.Controls.Add(new Label { Text = "Samples", AutoSize = true, Margin = new Padding(3, 8, 3, 3) });
            settings.Controls.Add(_sampleCount);
            settings.Controls.Add(new Label { Text = "Period in microseconds (0 = the device period)", AutoSize = true, Margin = new Padding(12, 8, 3, 3) });
            settings.Controls.Add(_samplePeriod);
            settings.Controls.Add(_devicePeriod);
            table.Controls.Add(settings, 0, 2);

            _chart = new ForceChart { Dock = DockStyle.Fill, Margin = new Padding(0, 0, 0, 8) };
            table.Controls.Add(_chart, 0, 3);

            _grid = new DataGridView
            {
                Dock = DockStyle.Fill,
                AllowUserToAddRows = false,
                AllowUserToDeleteRows = false,
                AllowUserToResizeRows = false,
                RowHeadersWidth = 56,
                AutoSizeColumnsMode = DataGridViewAutoSizeColumnsMode.Fill,
                Enabled = false,
                BackgroundColor = ExplorerTheme.Card,
                BorderStyle = BorderStyle.None,
                AccessibleName = "Custom force samples",
                Font = ExplorerTheme.Ui,
            };
            _grid.Columns.Add(new DataGridViewTextBoxColumn { HeaderText = "Force (-10000 to 10000)", Name = "force", ValueType = typeof(int) });
            _grid.DefaultCellStyle.SelectionBackColor = ExplorerTheme.LessonBack;
            _grid.DefaultCellStyle.SelectionForeColor = Color.Black;
            _grid.CellValidating += GridCellValidating;
            _grid.CellValueChanged += OnCellValueChanged;
            _rowBack = _grid.DefaultCellStyle.BackColor;
            _rowSelected = _grid.DefaultCellStyle.SelectionBackColor;
            table.Controls.Add(_grid, 0, 4);

            _apply = new Button { Text = "Apply samples", AutoSize = true, Enabled = false, Padding = new Padding(8, 2, 8, 2), Margin = new Padding(16, 3, 3, 3) };
            ExplorerTheme.StylePrimary(_apply);
            _apply.Click += (s, e) => ApplyRequested?.Invoke(this, EventArgs.Empty);
            _sendOnEdit = new CheckBox { Text = "Send on every edit", AutoSize = true, Enabled = false, Margin = new Padding(12, 6, 3, 3) };
            var fill = new Button { Text = "Fill sine", AutoSize = true, Enabled = false };
            ExplorerTheme.StyleSecondary(fill);
            fill.Click += (s, e) => FillSine();
            var zero = new Button { Text = "Fill zeros", AutoSize = true, Enabled = false };
            ExplorerTheme.StyleSecondary(zero);
            zero.Click += (s, e) => FillConstant(0);
            _enable.CheckedChanged += (s, e) => { fill.Enabled = zero.Enabled = _enable.Checked; };
            _status = new Label { Text = "Not created", AutoSize = true, ForeColor = ExplorerTheme.Muted, Margin = new Padding(16, 8, 3, 3) };
            settings.Controls.Add(_apply);
            settings.Controls.Add(_sendOnEdit);
            settings.Controls.Add(fill);
            settings.Controls.Add(zero);
            settings.Controls.Add(_status);

            Controls.Add(table);
            ShowIdleBanner();
            RebuildRows();
            WriteLessonValues();
        }

        public bool IsEffectEnabled => _enable.Checked;

        /// <summary>Sample period in microseconds; 0 keeps the DIDEVCAPS period the DLL used when it created the effect.</summary>
        public uint SamplePeriod => (uint)_samplePeriod.Value;

        /// <summary>The force samples as currently edited, clamped to the DirectInput range.</summary>
        public int[] Samples
        {
            get
            {
                var result = new int[_grid.Rows.Count];
                for (int i = 0; i < result.Length; i++)
                {
                    object v = _grid.Rows[i].Cells[0].Value;
                    int value = v is int iv ? iv : int.TryParse(Convert.ToString(v), out int parsed) ? parsed : 0;
                    result[i] = Math.Max(-10000, Math.Min(10000, value));
                }
                return result;
            }
        }

        /// <summary>Small line under the buttons. The route banner is separate and is not changed here.</summary>
        public void SetStatus(string text, bool isError = false)
        {
            _status.Text = text;
            _status.ForeColor = isError ? ExplorerTheme.DangerText : ExplorerTheme.Text;
        }

        /// <summary>
        /// nativeFailureText is the described CreateEffect result when route is ConstantForcePlayback.
        /// sampleIndex is the sample currently being sent, or -1.
        /// </summary>
        public void ShowRoute(CustomForceRoute route, string nativeFailureText, int sampleIndex)
        {
            if (route == CustomForceRoute.Native)
                ShowBanner(ExplorerTheme.Success, ExplorerTheme.SuccessBack, ExplorerTheme.SuccessText, "Native custom force", NativeBody);
            else if (route == CustomForceRoute.ConstantForcePlayback)
            {
                string code = string.IsNullOrEmpty(nativeFailureText) ? "a failure" : nativeFailureText;
                ShowBanner(ExplorerTheme.Warning, ExplorerTheme.WarningBack, ExplorerTheme.WarningText,
                    "Native custom force did not play",
                    "CreateEffect(GUID_CustomForce) returned " + code + ". The device lists this effect, then rejects the download. These samples are playing as a constant force, with the same numbers and the same timing. Positive force matches a positive constant force. The gold marker is the sample the wheel is receiving now.");
            }
            else
                ShowIdleBanner();
            SetPlayhead(route == CustomForceRoute.NotCreated ? -1 : sampleIndex);
        }

        public void ShowRouteUnavailable(string reason)
        {
            ShowBanner(ExplorerTheme.NeutralAccent, ExplorerTheme.NeutralBack, ExplorerTheme.Text, "Playback route unknown", reason);
        }

        public void ShowDevicePeriod(uint ffSamplePeriodMicroseconds)
        {
            _devicePeriod.Text = ffSamplePeriodMicroseconds == 0 ? "device reports no FF sample period" : $"device FF sample period: {ffSamplePeriodMicroseconds:N0} us";
        }

        public void ResetToDisabled(string status)
        {
            _silent = true;
            try { _enable.Checked = false; }
            finally { _silent = false; }
            SetEditingEnabled(false);
            _status.Text = status;
            _status.ForeColor = ExplorerTheme.Muted;
            ShowIdleBanner();
            SetPlayhead(-1);
        }

        public void EnableFailed(string reason)
        {
            _silent = true;
            try { _enable.Checked = false; }
            finally { _silent = false; }
            SetEditingEnabled(false);
            _status.Text = reason;
            _status.ForeColor = ExplorerTheme.DangerText;
            ShowBanner(ExplorerTheme.Danger, Color.FromArgb(0xFD, 0xF6, 0xF6), ExplorerTheme.DangerText, "Could not create the effect", reason);
            SetPlayhead(-1);
        }

        public void SetAvailable(bool available, string reason)
        {
            if (!available && _enable.Checked) ResetToDisabled(reason);
            _enable.Enabled = available;
            _playSample.Enabled = available;
            if (!available)
            {
                _status.Text = reason;
                _status.ForeColor = ExplorerTheme.Muted;
                ShowIdleBanner();
                SetPlayhead(-1);
            }
        }

        private void ShowIdleBanner()
        {
            ShowBanner(ExplorerTheme.NeutralAccent, ExplorerTheme.NeutralBack, ExplorerTheme.Text, IdleTitle, IdleBody);
        }

        private void ShowBanner(Color accent, Color back, Color title, string titleText, string bodyText)
        {
            if (titleText == _bannerTitleText && bodyText == _bannerBodyText && _accent.BackColor == accent) return;
            _bannerTitleText = titleText;
            _bannerBodyText = bodyText;
            _accent.BackColor = accent;
            _accent.Parent.BackColor = back;
            _bannerTitle.Parent.BackColor = back;
            _bannerTitle.BackColor = back;
            _bannerBody.BackColor = back;
            _bannerTitle.ForeColor = title;
            _bannerBody.ForeColor = ExplorerTheme.Text;
            _bannerTitle.Text = titleText;
            _bannerBody.Text = bodyText;
        }

        private void LoadSampleAndPlay(object sender, EventArgs e)
        {
            WriteLessonValues();
            if (!_enable.Enabled) return;
            if (!_enable.Checked) _enable.Checked = true;
            if (_enable.Checked) ApplyRequested?.Invoke(this, EventArgs.Empty);
        }

        private void SetEditingEnabled(bool enabled)
        {
            _sampleCount.Enabled = _samplePeriod.Enabled = _grid.Enabled = _apply.Enabled = _sendOnEdit.Enabled = enabled;
        }

        private void OnCellValueChanged(object sender, DataGridViewCellEventArgs e)
        {
            if (_rebuildDepth > 0) return;
            RefreshWave();
            if (_sendOnEdit.Checked && _enable.Checked) ApplyRequested?.Invoke(this, EventArgs.Empty);
        }

        private void RebuildRows()
        {
            _rebuildDepth++;
            try
            {
                int wanted = (int)_sampleCount.Value;
                while (_grid.Rows.Count > wanted) _grid.Rows.RemoveAt(_grid.Rows.Count - 1);
                while (_grid.Rows.Count < wanted)
                {
                    int index = _grid.Rows.Add();
                    _grid.Rows[index].Cells[0].Value = 0;
                }
                for (int i = 0; i < _grid.Rows.Count; i++) _grid.Rows[i].HeaderCell.Value = (i + 1).ToString();
            }
            finally { _rebuildDepth--; }
            if (_rebuildDepth == 0)
            {
                if (_playIndex >= _grid.Rows.Count) SetPlayhead(-1);
                else RefreshWave();
            }
        }

        private void WriteLessonValues()
        {
            _rebuildDepth++;
            try
            {
                _sampleCount.Value = Lesson.Length;
                _samplePeriod.Value = LessonPeriodUs;
                for (int i = 0; i < Lesson.Length && i < _grid.Rows.Count; i++) _grid.Rows[i].Cells[0].Value = Lesson[i];
            }
            finally { _rebuildDepth--; }
            _grid.ClearSelection();
            RefreshWave();
        }

        private void RefreshWave()
        {
            _chart.Set(Samples, _playIndex < 0 ? -1 : _playIndex);
        }

        private void SetPlayhead(int index)
        {
            if (index == _playIndex) return;
            PaintRow(_playIndex, false);
            _playIndex = index;
            PaintRow(_playIndex, true);
            RefreshWave();
        }

        private void PaintRow(int index, bool current)
        {
            if (index < 0 || index >= _grid.Rows.Count) return;
            var style = _grid.Rows[index].DefaultCellStyle;
            style.BackColor = current ? ExplorerTheme.PlayheadRow : _rowBack;
            style.SelectionBackColor = current ? ExplorerTheme.Playhead : _rowSelected;
        }

        private void FillSine()
        {
            int n = _grid.Rows.Count;
            _rebuildDepth++;
            try
            {
                for (int i = 0; i < n; i++) _grid.Rows[i].Cells[0].Value = (int)Math.Round(10000 * Math.Sin(2 * Math.PI * i / n));
            }
            finally { _rebuildDepth--; }
            RefreshWave();
            if (_sendOnEdit.Checked && _enable.Checked) ApplyRequested?.Invoke(this, EventArgs.Empty);
        }

        private void FillConstant(int value)
        {
            _rebuildDepth++;
            try
            {
                for (int i = 0; i < _grid.Rows.Count; i++) _grid.Rows[i].Cells[0].Value = value;
            }
            finally { _rebuildDepth--; }
            RefreshWave();
            if (_sendOnEdit.Checked && _enable.Checked) ApplyRequested?.Invoke(this, EventArgs.Empty);
        }

        // Smoothstep, the usual ease-in-out curve 3t^2 - 2t^3 (Ken Perlin). t runs from 0 at the first
        // sample of a phase to 1 at the last, so each phase starts and ends on its endpoint.
        private static int Ease(int from, int to, int index, int lastIndex)
        {
            double t = lastIndex <= 0 ? 1d : (double)index / lastIndex;
            double s = t * t * (3d - 2d * t);
            return (int)Math.Round(from + (to - from) * s);
        }

        private static int[] BuildLesson()
        {
            var samples = new int[38];
            int n = 0;
            for (int i = 0; i < 8; i++) samples[n++] = Ease(0, 8000, i, 7);
            for (int i = 0; i < 7; i++) samples[n++] = (i % 2 == 0) ? 8000 : 3000;
            for (int i = 0; i < 8; i++) samples[n++] = Ease(8000, -8000, i, 7);
            for (int i = 0; i < 7; i++) samples[n++] = (i % 2 == 0) ? -8000 : -3000;
            for (int i = 0; i < 8; i++) samples[n++] = Ease(-8000, 0, i, 7);
            if (n != samples.Length) throw new InvalidOperationException("Ease-and-buzz phase lengths no longer add up to " + samples.Length + ".");
            return samples;
        }

        private void GridCellValidating(object sender, DataGridViewCellValidatingEventArgs e)
        {
            if (!int.TryParse(Convert.ToString(e.FormattedValue), out int value) || value < -10000 || value > 10000)
            {
                _grid.Rows[e.RowIndex].ErrorText = "Enter a whole number from -10000 to 10000";
                e.Cancel = true;
            }
            else
            {
                _grid.Rows[e.RowIndex].ErrorText = "";
            }
        }

        private sealed class ForceChart : Control
        {
            private int[] _samples = Array.Empty<int>();
            private int _index = -1;

            public ForceChart()
            {
                SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.UserPaint | ControlStyles.ResizeRedraw, true);
                BackColor = ExplorerTheme.ChartBack;
                ForeColor = ExplorerTheme.ChartText;
                AccessibleName = "Custom force waveform";
            }

            public void Set(int[] samples, int index)
            {
                bool same = index == _index && samples.Length == _samples.Length;
                if (same)
                {
                    for (int i = 0; i < samples.Length; i++)
                    {
                        if (samples[i] != _samples[i]) { same = false; break; }
                    }
                }
                if (same) return;
                _samples = samples;
                _index = index;
                AccessibleDescription = Readout();
                Invalidate();
            }

            private string Readout()
            {
                if (_samples.Length == 0) return "No samples";
                if (_index < 0 || _index >= _samples.Length) return _samples.Length + " samples";
                return $"Now: sample {_index + 1} of {_samples.Length}, force {_samples[_index]}";
            }

            protected override void OnPaint(PaintEventArgs e)
            {
                Graphics g = e.Graphics;
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.Clear(BackColor);
                var plot = new Rectangle(56, 26, Math.Max(8, Width - 72), Math.Max(8, Height - 70));
                using (var axis = new Pen(ExplorerTheme.ChartGrid))
                using (var zero = new Pen(ExplorerTheme.ChartZero))
                using (var grid = new Pen(ExplorerTheme.ChartGrid))
                using (var pos = new SolidBrush(ExplorerTheme.Positive))
                using (var neg = new SolidBrush(ExplorerTheme.Negative))
                using (var gold = new Pen(ExplorerTheme.Playhead, 2f))
                using (var text = new SolidBrush(ForeColor))
                using (var dim = new SolidBrush(ExplorerTheme.ChartDim))
                using (var font = new Font(ExplorerTheme.Ui.FontFamily, 8f))
                {
                    g.DrawString(Readout(), font, text, 8, 6);
                    float mid = plot.Top + plot.Height / 2f;
                    float scale = (plot.Height / 2f - 6f) / 10000f;
                    g.DrawLine(grid, plot.Left, mid - 5000 * scale, plot.Right, mid - 5000 * scale);
                    g.DrawLine(grid, plot.Left, mid + 5000 * scale, plot.Right, mid + 5000 * scale);
                    g.DrawLine(zero, plot.Left, mid, plot.Right, mid);
                    g.DrawString("+10000", font, dim, 0, plot.Top - 2);
                    g.DrawString("0", font, dim, 24, mid - 8);
                    g.DrawString("-10000", font, dim, 0, plot.Bottom - 14);
                    if (_samples.Length > 0)
                    {
                        float slot = plot.Width / (float)_samples.Length;
                        for (int i = 0; i < _samples.Length; i++)
                        {
                            int sample = Math.Max(-10000, Math.Min(10000, _samples[i]));
                            float x = plot.Left + i * slot;
                            float h = Math.Abs(sample) * scale;
                            var bar = sample >= 0
                                ? new RectangleF(x + 3, mid - h, Math.Max(2, slot - 6), h)
                                : new RectangleF(x + 3, mid, Math.Max(2, slot - 6), h);
                            if (h > 0.5f) g.FillRectangle(sample >= 0 ? pos : neg, bar);
                            if (i == _index) g.DrawRectangle(gold, x + 1, plot.Top, Math.Max(2, slot - 3), plot.Height);
                            if (_samples.Length <= 16)
                            {
                                string n = (i + 1).ToString();
                                var size = g.MeasureString(n, font);
                                g.DrawString(n, font, i == _index ? text : dim, x + (slot - size.Width) / 2f, plot.Bottom + 4);
                            }
                        }
                    }
                    g.DrawString("Blue is positive.   Red is negative.   The gold outline is the sample playing now.", font, dim, 8, Height - 16);
                    g.DrawRectangle(axis, 0, 0, Width - 1, Height - 1);
                }
            }
        }
    }
}
