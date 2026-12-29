using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Windows.Forms;

namespace USMProject {
internal static class FolderPick {
    [ComImport,Guid("DC1C5A9C-E88A-4DDE-A5A1-60F82A20AEF7")] class OpenDialog {}
    [ComImport,Guid("42F85136-DB7E-439C-85F1-E4075D135FC8"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IFileDialog {
        [PreserveSig] int Show(IntPtr owner);
        void SetFileTypes();void SetFileTypeIndex();void GetFileTypeIndex();void Advise();void Unadvise();
        void SetOptions(uint options);void GetOptions(out uint options);void SetDefaultFolder();
        void SetFolder(IShellItem folder);void GetFolder();void GetCurrentSelection();
        void SetFileName();void GetFileName();void SetTitle([MarshalAs(UnmanagedType.LPWStr)]string title);
        void SetOkButtonLabel();void SetFileNameLabel();void GetResult(out IShellItem item);
    }
    [ComImport,Guid("43826D1E-E718-42EE-BC55-A1E261C37BFE"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IShellItem {
        void BindToHandler();void GetParent();
        void GetDisplayName(uint which,[MarshalAs(UnmanagedType.LPWStr)]out string name);
    }
    [DllImport("shell32.dll",CharSet=CharSet.Unicode,ExactSpelling=true)]
    static extern int SHCreateItemFromParsingName(string path,IntPtr ctx,ref Guid iid,out IShellItem item);
    internal static string Show(Form owner,string path,string title){
        IFileDialog dialog=null;
        IShellItem folder=null,result=null;
        try{
            dialog=(IFileDialog)new OpenDialog();
            uint opts;dialog.GetOptions(out opts);
            // Pick an existing directory with the standard Explorer address bar.
            dialog.SetOptions(opts|0x20u|0x40u|0x800u);
            dialog.SetTitle(title);
            Guid iid=typeof(IShellItem).GUID;
            if(Directory.Exists(path) && SHCreateItemFromParsingName(path,IntPtr.Zero,ref iid,out folder)==0)
                dialog.SetFolder(folder);
            int hr=dialog.Show(owner.Handle);
            if(hr==unchecked((int)0x800704C7))return null;
            Marshal.ThrowExceptionForHR(hr);
            dialog.GetResult(out result);
            string selected;result.GetDisplayName(0x80058000u,out selected);
            return selected;
        }catch(COMException){
            using(var pick=new FolderBrowserDialog()){
                pick.ShowNewFolderButton=false;pick.Description=title;
                if(Directory.Exists(path))pick.SelectedPath=path;
                return pick.ShowDialog(owner)==DialogResult.OK?pick.SelectedPath:null;
            }
        }finally{
            if(result!=null)Marshal.ReleaseComObject(result);
            if(folder!=null)Marshal.ReleaseComObject(folder);
            if(dialog!=null)Marshal.ReleaseComObject(dialog);
        }
    }
}
}
