// Runs on a separate Windows desktop and closes only its own benchmark window.
using System;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
public static class StartupBenchmark {
    [StructLayout(LayoutKind.Sequential, CharSet=CharSet.Unicode)] struct Startup {
        public int cb; public string reserved, desktop, title;
        public int x,y,xSize,ySize,xChars,yChars,fill,flags;
        public short show,reservedBytes; public IntPtr reservedPointer,input,output,error;
    }
    [StructLayout(LayoutKind.Sequential)] struct ProcessInfo { public IntPtr process,thread; public int pid,tid; }
    delegate bool EnumWindow(IntPtr window, IntPtr parameter);
    [DllImport("user32.dll",CharSet=CharSet.Unicode,SetLastError=true)] static extern IntPtr CreateDesktopW(string name,IntPtr device,IntPtr mode,int flags,uint access,IntPtr security);
    [DllImport("user32.dll")] static extern bool CloseDesktop(IntPtr desktop);
    [DllImport("user32.dll")] static extern bool EnumDesktopWindows(IntPtr desktop,EnumWindow callback,IntPtr parameter);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetWindowTextW(IntPtr window,StringBuilder text,int count);
    [DllImport("user32.dll")] static extern bool PostMessageW(IntPtr window,uint message,IntPtr w,IntPtr l);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)] static extern bool CreateProcessW(string app,StringBuilder command,IntPtr ps,IntPtr ts,bool inherit,uint flags,IntPtr environment,string directory,ref Startup startup,out ProcessInfo process);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr handle);
    [DllImport("kernel32.dll")] static extern uint WaitForSingleObject(IntPtr handle,uint timeout);
    [DllImport("kernel32.dll")] static extern bool GetExitCodeProcess(IntPtr handle,out int code);
    static string Quote(string value) { return "\""+value.Replace("\"","\\\"")+"\""; }
    static int RunTest(string[] args, bool visible=false) {
        if(args.Length<3 || !System.IO.File.Exists(args[1]) || !System.IO.Directory.Exists(args[2]))return 2;
        IntPtr desktop=visible?IntPtr.Zero:CreateDesktopW("YoungcraftVerification",IntPtr.Zero,IntPtr.Zero,0,0x10000000,IntPtr.Zero);
        if(!visible && desktop==IntPtr.Zero)throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
        ProcessInfo pi=new ProcessInfo();
        try {
            Startup si=new Startup();si.cb=Marshal.SizeOf(typeof(Startup));si.desktop=visible?"winsta0\\default":"YoungcraftVerification";
            var command=new StringBuilder(Quote(args[1]));for(int i=3;i<args.Length;i++)command.Append(" "+Quote(args[i]));
            if(!CreateProcessW(args[1],command,IntPtr.Zero,IntPtr.Zero,false,0x08000000,IntPtr.Zero,args[2],ref si,out pi))throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
            while(WaitForSingleObject(pi.process,500)==258){}
            int code;if(!GetExitCodeProcess(pi.process,out code))return 3;return code;
        } finally {if(pi.thread!=IntPtr.Zero)CloseHandle(pi.thread);if(pi.process!=IntPtr.Zero)CloseHandle(pi.process);if(desktop!=IntPtr.Zero)CloseDesktop(desktop);}
    }
    public static int Main(string[] args) {
        if(args.Length>0 && args[0]=="--test")return RunTest(args);
        if(args.Length>0 && args[0]=="--test-visible")return RunTest(args,true);
        bool visible=args.Length>0 && args[0]=="--visible";
        if(visible){var rest=new string[args.Length-1];Array.Copy(args,1,rest,0,rest.Length);args=rest;}
        if(args.Length<2) return 2;
        IntPtr desktop=visible?IntPtr.Zero:CreateDesktopW("YoungcraftStartupBenchmark",IntPtr.Zero,IntPtr.Zero,0,0x10000000,IntPtr.Zero);
        if(!visible && desktop==IntPtr.Zero) throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
        try {
            Console.WriteLine("trial,window_ms,document_title_ms");
            for(int trial=1;trial<=5;trial++) {
                ProcessInfo pi; Startup si=new Startup();si.cb=Marshal.SizeOf(typeof(Startup));si.desktop=visible?"winsta0\\default":"YoungcraftStartupBenchmark";
                string file=args.Length>2?args[2]:"";
                DateTime started=DateTime.Now;var clock=Stopwatch.StartNew();Process native=null;
                if(!CreateProcessW(args[0],new StringBuilder("\""+args[0]+"\" --new-window"+(file.Length>0?" \""+file+"\"":"")),IntPtr.Zero,IntPtr.Zero,false,0x08000000,IntPtr.Zero,args[1],ref si,out pi))
                    throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
                CloseHandle(pi.thread);CloseHandle(pi.process);
                long shown=-1,loaded=-1;IntPtr main=IntPtr.Zero;
                while(clock.ElapsedMilliseconds<120000) {
                    if(desktop!=IntPtr.Zero)EnumDesktopWindows(desktop,delegate(IntPtr w,IntPtr p) {
                        if(!IsWindowVisible(w))return true;
                        var title=new StringBuilder(1024);GetWindowTextW(w,title,title.Capacity);
                        if(title.ToString().IndexOf("Youngcraft",StringComparison.OrdinalIgnoreCase)>=0) {
                            main=w;if(shown<0)shown=clock.ElapsedMilliseconds;
                            if(file.Length==0 || title.ToString().IndexOf(System.IO.Path.GetFileName(file),StringComparison.OrdinalIgnoreCase)>=0)loaded=clock.ElapsedMilliseconds;
                        }
                        return true;
                    },IntPtr.Zero);
                    foreach(var candidate in Process.GetProcessesByName("Youngcraft")) {
                        try {
                            if(candidate.StartTime<started.AddMilliseconds(-50))continue;
                            native=candidate;candidate.Refresh();string title=candidate.MainWindowTitle;
                            if(candidate.MainWindowHandle==IntPtr.Zero || title.IndexOf("Youngcraft",StringComparison.OrdinalIgnoreCase)<0)continue;
                            native=candidate;main=candidate.MainWindowHandle;if(shown<0)shown=clock.ElapsedMilliseconds;
                            if(file.Length==0 || title.IndexOf(System.IO.Path.GetFileName(file),StringComparison.OrdinalIgnoreCase)>=0)loaded=clock.ElapsedMilliseconds;
                        } catch(InvalidOperationException) {}
                    }
                    if(loaded>=0)break;Thread.Sleep(5);
                }
                if(main==IntPtr.Zero)throw new Exception("No benchmark workspace appeared.");
                PostMessageW(main,0x0010,IntPtr.Zero,IntPtr.Zero);
                // Allow the benchmark-owned process to flush its normal close path.
                Thread.Sleep(500);
                // These processes were created by this trial with an unmodified test file.
                if(native!=null && !native.HasExited) {native.Kill();native.WaitForExit();}
                Console.WriteLine(trial+","+shown+","+loaded);
            }
        } finally {if(desktop!=IntPtr.Zero)CloseDesktop(desktop);}
        return 0;
    }
}
