"""Standalone Windows frontend."""
import sys, os, threading, queue
from pathlib import Path
import tkinter as tk
from tkinter import ttk, filedialog, messagebox
from build import build

def main():
    root = tk.Tk()
    root.title("Episode I  |  Restoration Builder")
    bg, panel, mint, white, muted = "#0b1725","#15293e","#78e0d1","#f2f7ff","#b5c8db"
    root.configure(bg=bg)
    root.minsize(720,550)
    root.columnconfigure(0,weight=1)
    root.option_add("*Font","{Segoe UI} 10")
    def label(text,size,color=white,bold=False):
        w=tk.Label(root,text=text,font=("Segoe UI",size,"bold" if bold else "normal"),fg=color,bg=bg,anchor="w")
        w.grid(sticky="ew",padx=30)
        return w
    label("PROJECT ZOHAR     /     EPISODE I                                       v0.5.0",10,mint,True).grid_configure(pady=(22,4))
    label("Albedo visual restoration",21,white,True)
    label("Build a private mod from your two game copies. English voices and captions stay enabled.",10,muted)
    home=Path(os.environ.get("APPDATA","."))/"zohar/data/x1/main.zpk"
    app=Path(sys.executable).parent
    defaults=[str(app) if (app/"zconv.exe").exists() else "",str(home) if home.is_file() else "","",str(Path.home()/"Downloads"/"episode1-restoration.zpk")]
    fields=[];controls=[]
    def button(parent,title,cmd,primary=False):
        b=tk.Button(parent,text=title,command=cmd,fg=bg if primary else white,bg=mint if primary else "#23425d",activebackground="#a2ece3",activeforeground=bg,relief="flat",bd=0,padx=15,pady=6,cursor="hand2",font=("Segoe UI",10,"bold"))
        controls.append(b)
        return b
    def browse(i):
        if i==0:
            s=filedialog.askdirectory(title="Choose the folder with zmod.exe and zconv.exe")
        elif i==3:
            s=filedialog.asksaveasfilename(title="Choose a new mod filename",initialfile="episode1-restoration.zpk",defaultextension=".zpk",filetypes=[("Mod pack","*.zpk")],confirmoverwrite=False)
        else:
            s=filedialog.askopenfilename(title="Choose your game copy",filetypes=[("ISO or converted pack","*.iso *.zpk")])
        if s: fields[i].set(s)
    for i,title in enumerate(["Project Zohar folder   ·   contains zconv.exe and zmod.exe","US game   ·   ISO or main.zpk","Japanese game   ·   original ISO or main.zpk","Save mod as   ·   choose a new file"]):
        label(title,10,white,True).grid_configure(pady=(10,3))
        row=tk.Frame(root,bg=panel)
        row.grid(sticky="ew",padx=30)
        var=tk.StringVar(value=defaults[i]);fields.append(var)
        e=tk.Entry(row,textvariable=var,relief="flat",bg=panel,fg=white,insertbackground=mint,disabledbackground=panel,disabledforeground=muted)
        e.pack(side="left",fill="x",expand=True,padx=10)
        controls.append(e)
        button(row,"Browse",lambda i=i:browse(i)).pack(side="right")
    effects=tk.BooleanVar(value=True)
    cb=tk.Checkbutton(root,text="Include experimental sound effects   ·   clear for untouched US audio",variable=effects,fg=white,bg=bg,selectcolor=panel,activeforeground=mint,activebackground=bg)
    cb.grid(sticky="w",padx=26,pady=(12,5));controls.append(cb)
    bar=ttk.Progressbar(root,mode="indeterminate")
    bar.grid(sticky="ew",padx=30,pady=7)
    status=label("Ready. Allow about 10 GB of free space per ISO.",10,muted)
    actions=tk.Frame(root,bg=bg);actions.grid(sticky="ew",padx=30,pady=(12,20))
    messages=queue.Queue();busy=False
    def work(args):
        try:
            build(args,lambda t:messages.put(("progress",t)))
            messages.put(("done",args[7]))
        except Exception as exc:messages.put(("error",str(exc)))
    def poll():
        nonlocal busy
        while not messages.empty():
            kind,msg=messages.get()
            if kind=="progress":status.config(text=msg);continue
            busy=False;bar.stop()
            for w in controls:w.config(state="normal")
            if kind=="done":
                status.config(text="Verified. Copy the file to mods/x1 and enable it in Project Zohar.",fg=mint)
                show.config(command=lambda p=msg:os.startfile(str(Path(p).parent)))
                show.pack(side="left")
            else:
                status.config(text="Build stopped. Check your paths and source editions.",fg="#ffb996")
                messagebox.showerror("Could not build",msg)
        if busy:root.after(150,poll)
    def start():
        nonlocal busy
        if busy:return
        paths=[v.get().strip().strip('"') for v in fields]
        if not all(paths):
            messagebox.showwarning("Missing path","Choose all four paths first.");return
        args=[s for pair in zip(("--tools","--us","--jp","--output"),paths) for s in pair]
        if not effects.get():args.append("--original-audio")
        busy=True;show.pack_forget();bar.start(12);status.config(fg=muted)
        for w in controls:w.config(state="disabled")
        threading.Thread(target=work,args=(args,),daemon=True).start()
        root.after(100,poll)
    show=button(actions,"Open output folder",lambda:None)
    button(actions,"Build mod",start,True).pack(side="right")
    root.protocol("WM_DELETE_WINDOW",lambda:messagebox.showinfo("Building","Please wait for verification and cleanup.") if busy else root.destroy())
    if sys.argv[1:2]==["--cli"]:
        root.withdraw()
        root.update_idletasks()
        build(sys.argv[2:])
        root.destroy()
    else:root.mainloop()

if __name__=="__main__":main()
