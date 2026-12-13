using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace DirectInputExplorer
{
    static class Program
    {
        /// <summary>
        ///  The main entry point for the application.
        /// </summary>
        [STAThread]
        static void Main()
        {
            // The native DLL copies LogMessage into the same file only when this is set. Do it before the DLL loads.
            Environment.SetEnvironmentVariable("DI_DEBUG_LOG", "1");
            DebugLog.StartSession();
            Application.ThreadException += (s, e) => DebugLog.Write("UI exception: " + e.Exception);
            AppDomain.CurrentDomain.UnhandledException += (s, e) => DebugLog.Write("Unhandled: " + e.ExceptionObject);
            Application.SetHighDpiMode(HighDpiMode.SystemAware);
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new MainForm());
        }
    }

    /// <summary>
    /// Session log shared with the native DLL. One file, so a debug run can be read without the Visual Studio Output window.
    /// </summary>
    static class DebugLog
    {
        public static readonly string Path = System.IO.Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
            "DirectInputForceFeedback", "debug.log");

        public static void StartSession()
        {
            try
            {
                Directory.CreateDirectory(System.IO.Path.GetDirectoryName(Path));
                File.WriteAllText(Path, $"=== DirectInput Explorer {DateTime.Now:yyyy-MM-dd HH:mm:ss} ==={Environment.NewLine}");
            }
            catch (Exception ex)
            {
                System.Diagnostics.Debug.WriteLine("DebugLog.StartSession: " + ex.Message);
            }
        }

        public static void Write(string message)
        {
            try
            {
                Directory.CreateDirectory(System.IO.Path.GetDirectoryName(Path));
                File.AppendAllText(Path, $"{DateTime.Now:HH:mm:ss.fff}  {message}{Environment.NewLine}");
            }
            catch (Exception ex)
            {
                System.Diagnostics.Debug.WriteLine("DebugLog.Write: " + ex.Message);
            }
        }
    }
}
