;;; tos-draw.el --- Sprites and pictures of TempleOS, drawn by TOS  -*- lexical-binding: t; -*-

;; THIS WORK IS IN THE PUBLIC DOMAIN.
;;
;;      THE AUTHOR(S) HEREBY DEDICATE THIS WORK TO THE PUBLIC DOMAIN AND WAIVE
;;      ALL RIGHTS TO THE WORK TO THE EXTENT PERMITTED BY APPLICABLE LAW. THIS
;;      STATEMENT IS AN OVERT AND IRREVOCABLE ACT THAT INDICATES THE INTENTION
;;      TO ABANDON THESE RIGHTS AND ALL ASSOCIATED RIGHTS UNDER COPYRIGHT LAW.
;;
;; THIS WORK IS PROVIDED "AS IS".
;;
;;      THIS WORK IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, INCLUDING
;;      BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF FITNESS FOR A PARTICULAR
;;      PURPOSE AND MERCHANTABILITY. IN NO EVENT SHALL THE AUTHOR(S) BE LIABLE
;;      FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, INCLUDING ANY CONSEQUENTIAL
;;      OR INCIDENTAL DAMAGES ARISING FROM, OUT OF, OR IN CONNECTION WITH THIS
;;      WORK, OR OTHER DEALINGS WITH THIS WORK TO THE EXTENT PERMITTED BY LAW.
;;
;; IN JURISDICTIONS WHERE THE ABOVE WAIVER IS NOT LEGALLY RECOGNIZED THIS WORK
;; IS LICENSED UNDER THE TERMS OF THE CREATIVE COMMONS ZERO CC0. THE AUTHOR(S)
;; GRANT FULL PERMISSION TO USE, COPY, MODIFY, REDISTRIBUTE OR SELL THIS WORK.
;;
;; Released into the Public Domain as of 2026.

;; Author: Claude (Anthropic) <noreply@anthropic.com>
;;	Jeremy Eaken (BooBite) <boobite@tuta.com>
;; Version: 0.1
;; Package-Requires: ((emacs "31.1"))
;; Keywords: multimedia, files

;;; Commentary:

;; Documents and sources of TempleOS can have sprites in them, some with
;; meshes, which spin, and a .GR file is a whole picture.  "tos extract", a
;; command of TOS, draws them as TempleOS does.  This package shows them in
;; Emacs.
;;
;;   M-x tos-draw-file                 all sprites of a file
;;   M-x tos-draw-view                 one of the current buffer, large
;;   M-x tos-draw-toggle-animations    meshes stand still, or spin again
;;
;; A .GR file, or .GR.Z, which TempleOS has compressed, is shown as a
;; picture when you visit it.
;;
;; The package is this one file.  To use it, put it, or the folder it is
;; in, on your `load-path', and write in your init file:
;;
;;   (require 'tos-draw)
;;
;; The program is the "tos" in the folder above this file, if there is
;; one, or else that in the variable `exec-path'; `tos-draw-program' can
;; name another.
;;
;; For Lisp programs, such as a mode for TempleOS's documents, there are:
;;
;; - `tos-draw-render', which draws many pictures in one run of the
;;   program, and remembers them, and `tos-draw-render-one'.
;;   `tos-draw-options' returns the options that the user's settings
;;   stand for.
;; - `tos-draw-image', which makes an image of a result, and
;;   `tos-draw-start-animation', which spins it.
;; - `tos-draw-buffer-bins' and `tos-draw-file-bins', which read the data
;;   behind the text of a document (BI=3), and `tos-draw-bin-pointer',
;;   which reads that of another file (BP="FILE,3").

;;; Code:

(require 'cl-lib)
(require 'image)
(require 'seq)
(require 'subr-x)
(require 'text-property-search)

(declare-function dired-get-filename "dired")

(defgroup tos-draw nil
  "Sprites and pictures of TempleOS, drawn by \"tos extract\"."
  :group 'multimedia
  :prefix "tos-draw-")

(defcustom tos-draw-program nil
  "The TOS program.
If nil, it is the one that TOS's build.sh makes, in the folder above
that of this file, or else the \"tos\" in the variable `exec-path'."
  :type '(choice (const :tag "Find it" nil) file)
  :risky t)

(defcustom tos-draw-scale nil
  "So many pixels wide and high each pixel of TempleOS is drawn.
With nil, a line of TempleOS's text, of 8 pixels, would be as high as one
here, so that a sprite is as large beside the text as in TempleOS."
  :type '(choice (const :tag "As the text" nil) (natnum :tag "Pixels")))

(defcustom tos-draw-background 'auto
  "What is behind a picture where it is transparent.
`auto' is white under a dark theme, since much in TempleOS is drawn in
black, and nothing under a light one; `paper' is white, as in TempleOS;
`transparent' is nothing; and a number is one of TempleOS's colors."
  :type '(choice (const :tag "White under a dark theme" auto)
                 (const :tag "White" paper)
                 (const :tag "Nothing" transparent)
                 (integer :tag "A color, 0 to 15")))

(defcustom tos-draw-animate t
  "Non-nil means that meshes spin, as in TempleOS.
\\[tos-draw-toggle-animations] changes it for a session."
  :type 'boolean)

;;;; The program

(defconst tos-draw--directory
  (file-name-directory (file-truename (or load-file-name buffer-file-name
                                          default-directory)))
  "The folder that this file is in.")

(defun tos-draw--program ()
  "Return the TOS program, or signal an error if there is none."
  (let ((built (expand-file-name "../tos" tos-draw--directory)))
    (cond (tos-draw-program
           (or (executable-find tos-draw-program)
               (user-error "`tos-draw-program' names no program: %s"
                           tos-draw-program)))
          ((and (file-regular-p built) (file-executable-p built)) built)
          ((executable-find "tos"))
          (t (user-error "Set `tos-draw-program' to the TOS program first")))))

(defun tos-draw--call (input &rest arguments)
  "Run the program with ARGUMENTS and the bytes INPUT.
Return its output, its exit status, and what it says about errors."
  (let ((program (tos-draw--program))
        (errors (make-temp-file "tos-draw-"))
        ;; No file is named here, and the current folder may be gone.
        (default-directory temporary-file-directory)
        (coding-system-for-read 'no-conversion)
        (coding-system-for-write 'no-conversion))
    (unwind-protect
        (with-temp-buffer
          (set-buffer-multibyte nil)
          (insert input)
          (let ((status (apply #'call-process-region (point-min) (point-max) program
                               t (list t errors) nil arguments)))
            (list (buffer-string) status
                  (let ((coding-system-for-read 'utf-8))
                    (with-temp-buffer
                      (insert-file-contents errors)
                      (string-trim (buffer-string)))))))
      (delete-file errors))))

;;;; Drawing

(defvar tos-draw--cache (make-hash-table :test #'equal)
  "The pictures that were drawn: (KIND OPTIONS SHA1) -> result.")

(defvar tos-draw--cache-size 0
  "How many bytes the pictures in `tos-draw--cache' have.")

(defconst tos-draw--cache-limit (ash 64 20)
  "When there are more bytes than this, `tos-draw--cache' is emptied.")

(defvar tos-draw--cache-program nil
  "The program that drew what is in `tos-draw--cache', and its time.")

(defvar tos-draw--files (make-hash-table :test #'equal)
  "Files that were read for bin pointers: FILE -> (TIME . BYTES).")

;;;###autoload
(defun tos-draw-clear-cache ()
  "Forget the pictures that were drawn so far."
  (interactive)
  (clrhash tos-draw--files)
  (clrhash tos-draw--cache)
  (setq tos-draw--cache-size 0))

(defun tos-draw--word (string)
  "Return STRING as a word of a request to \"tos extract batch\".
It is in TempleOS's character set, code page 437, and %XX stands for a
byte that isn't printable ASCII, for a blank, and for %."
  (if (string-empty-p string)
      "%00"                             ; the end of a string in C
    (mapconcat (lambda (byte)
                 (if (and (< 32 byte 127) (/= byte ?%)) (string byte)
                   (format "%%%02X" byte)))
               (if (multibyte-string-p string)
                   (encode-coding-string string 'cp437-unix)
                 string))))

(defun tos-draw--answers (output)
  "Return the answers in OUTPUT, which is from \"tos extract batch\".
Each is a list as in its header, with the picture as :data."
  (let (answers)
    (with-temp-buffer
      (set-buffer-multibyte nil)
      (insert output)
      (goto-char (point-min))
      (ignore-errors                    ; the last one may be cut off
        (while (not (eobp))
          (let* ((answer (cddr (read (current-buffer)))) ; behind :index N
                 (size (plist-get answer :bytes)))
            (forward-char)              ; the end of the line
            (when size
              (setq answer (plist-put answer :data
                                      (buffer-substring (point) (+ (point) size))))
              (forward-char size))
            (push answer answers)))))
    (nreverse answers)))

(defun tos-draw--run (requests)
  "Draw REQUESTS with one run of the program, and return the results.
They are those of `tos-draw-render', but where the program itself has
failed there is a :failed, too."
  (condition-case err
      (pcase-let* ((`(,output ,status ,errors)
                    (tos-draw--call
                     (mapconcat (pcase-lambda (`(,kind ,data . ,options))
                                  (concat (format "%d %s\n" (length data)
                                                  (mapconcat #'tos-draw--word
                                                             (cons kind options) " "))
                                          data))
                                requests)
                     "extract" "batch"))
                   (answers (tos-draw--answers output))
                   (missing (- (length requests) (length answers))))
        (append answers
                (make-list (max 0 missing)
                           (list :error (if (string-empty-p errors)
                                            (format "The program ended with status %s" status)
                                          (string-remove-prefix "tos: " errors))
                                 :failed t))))
    (error (make-list (length requests)
                      (list :error (error-message-string err) :failed t)))))

(defun tos-draw--key (request)
  "Return what REQUEST is known by in `tos-draw--cache'."
  (list (car request) (cddr request) (secure-hash 'sha1 (cadr request))))

(defun tos-draw--remember (key result)
  "Put RESULT into the cache as KEY."
  (when (> (cl-incf tos-draw--cache-size (length (plist-get result :data)))
           tos-draw--cache-limit)
    (tos-draw-clear-cache)
    (setq tos-draw--cache-size (length (plist-get result :data))))
  (puthash key result tos-draw--cache))

(defun tos-draw--check-program ()
  "Empty the cache if another program has filled it."
  (when-let* ((program (ignore-errors (tos-draw--program))))
    (let ((now (list program (file-attribute-modification-time
                              (file-attributes (file-truename program))))))
      (unless (equal now tos-draw--cache-program)
        (tos-draw-clear-cache)
        (setq tos-draw--cache-program now)))))

(defun tos-draw-render (requests)
  "Draw REQUESTS with \"tos extract batch\", and return the results.
A request is a list (KIND DATA . OPTIONS).  KIND is \"sprite\" or \"gr\",
DATA is the bytes of the sprite or of the .GR file, a unibyte string, and
OPTIONS are strings: options of \"tos extract\", such as \"--scale\" \"2\".

The results come in the same order.  Each is a property list that says
what the picture is, such as (:type png :width 48 :height 24 ...), with
the picture as :data, a unibyte string; or it is (:error MESSAGE).  The
program tells the same with its option --header.

There is one run of the program for all, and none for what was drawn
before; `tos-draw-clear-cache' forgets that."
  (tos-draw--check-program)
  (let ((keys (mapcar #'tos-draw--key requests))
        results todo)
    (cl-loop for request in requests for key in keys
             for known = (gethash key tos-draw--cache)
             do (cond (known (push (cons key known) results))
                      ((not (assoc key todo)) (push (cons key request) todo))))
    (when todo
      (setq todo (nreverse todo))
      (cl-loop for (key) in todo for result in (tos-draw--run (mapcar #'cdr todo))
               do (push (cons key result) results)
               unless (plist-get result :failed) do (tos-draw--remember key result)))
    (mapcar (lambda (key) (cdr (assoc key results))) keys)))

(defun tos-draw-render-one (kind data &rest options)
  "Draw one picture, of KIND, from DATA with OPTIONS, and return the result.
These are as in `tos-draw-render', which draws many faster."
  (car (tos-draw-render (list (cons kind (cons data options))))))

;;;; Showing

(defun tos-draw-displayable-p ()
  "Return non-nil if the selected frame can show pictures."
  (and (display-images-p) (image-type-available-p 'png)))

(defun tos-draw--default-scale ()
  "Return the scale that the option `tos-draw-scale' stands for."
  (or tos-draw-scale
      (if (display-graphic-p) (max 1 (round (frame-char-height) 8)) 1)))

(defun tos-draw-options (&optional scale)
  "Return the options for `tos-draw-render' that the user's settings stand for.
SCALE is used instead of that of `tos-draw-scale'."
  (let ((background (pcase tos-draw-background
                      ('paper 15)
                      ('transparent nil)
                      ((pred integerp) tos-draw-background)
                      (_ (and (eq (frame-parameter nil 'background-mode) 'dark) 15)))))
    (append (list "--scale" (number-to-string (or scale (tos-draw--default-scale))))
            (when background (list "--bg" (number-to-string background)))
            ;; Without this, a mesh is a GIF.
            (unless (and tos-draw-animate (image-type-available-p 'gif))
              (list "--format" "png")))))

(defun tos-draw-image (result &rest properties)
  "Return an image of RESULT, one of those of `tos-draw-render'.
PROPERTIES are for `create-image'.  Emacs won't scale the image, as it was
drawn to scale."
  (apply #'create-image (plist-get result :data) (plist-get result :type) t
         (append properties '(:scale 1))))

;;;; Animation

;; The program draws one turn of a mesh as a GIF.  Emacs's `image-animate'
;; isn't used for it: that ends for good once the frames come two seconds
;; late, and one slow command is enough for that.  Here one timer moves on
;; all pictures that can be seen, each to the frame that its time has come
;; for.

(defvar-local tos-draw--animations nil
  "The pictures of this buffer that spin: lists (IMAGE FRAMES DELAY PLACE).
DELAY is in seconds.")

(defvar tos-draw--animated nil
  "The buffers that have `tos-draw--animations'.")

(defvar tos-draw--timer nil
  "The timer that calls `tos-draw--tick', or nil.")

(defun tos-draw--start-timer (seconds)
  "Call `tos-draw--tick' in SECONDS, unless there is nothing to do."
  (when (timerp tos-draw--timer) (cancel-timer tos-draw--timer))
  (setq tos-draw--timer
        (and tos-draw--animated tos-draw-animate
             (run-at-time seconds nil #'tos-draw--tick))))

(defun tos-draw-start-animation (image result &optional place)
  "Have IMAGE spin while it can be seen, if RESULT has more than one frame.
IMAGE was made by `tos-draw-image' of RESULT, and is in the current
buffer: at PLACE, an overlay or a marker, or with nil at any place.  Call
`tos-draw-stop-animations' before you draw the buffer again."
  (let ((frames (plist-get result :frames))
        (delay (plist-get result :delay)))
    (when (and (natnump frames) (> frames 1) (eq (image-property image :type) 'gif))
      (push (list image frames (/ (max 1 (or delay 1)) 100.0) place) tos-draw--animations)
      (cl-pushnew (current-buffer) tos-draw--animated)
      (unless tos-draw--timer (tos-draw--start-timer 0.04)))))

(defun tos-draw-stop-animations ()
  "Have the pictures of the current buffer stand still."
  (when (tos-draw-displayable-p)
    ;; Emacs keeps what it has decoded.
    (pcase-dolist (`(,image . ,_) tos-draw--animations) (clear-image-cache nil image)))
  (setq tos-draw--animations nil))

(defun tos-draw--in-sight-p (place windows)
  "Return non-nil if PLACE, an overlay or a marker or nil, is in one of WINDOWS."
  (or (null place)
      (when-let* ((at (if (overlayp place) (overlay-start place) (marker-position place))))
        (seq-some (lambda (window) (<= (window-start window) at (window-end window)))
                  windows))))

(defun tos-draw--move (now windows)
  "Show the frames for the time NOW of what spins in the current buffer.
It is shown in WINDOWS."
  (let (changed)
    (pcase-dolist (`(,image ,frames ,delay ,place) tos-draw--animations)
      (let ((frame (mod (floor now delay) frames)))
        (when (and (/= frame (or (image-property image :index) 0))
                   (tos-draw--in-sight-p place windows))
          (setf (image-property image :index) frame)
          (setq changed t))))
    (when changed (force-window-update (current-buffer)))))

(defun tos-draw--tick ()
  "Move on the pictures that can be seen, and come again."
  (let ((now (float-time)) seen)
    (dolist (buffer tos-draw--animated)
      (if (not (and (buffer-live-p buffer) (buffer-local-value 'tos-draw--animations buffer)))
          (setq tos-draw--animated (delq buffer tos-draw--animated))
        (when-let* ((windows (get-buffer-window-list buffer nil 'visible)))
          (setq seen t)
          (with-current-buffer buffer
            (condition-case err
                (tos-draw--move now windows)
              (error (setq tos-draw--animations nil)
                     (message "Animation: %s" (error-message-string err))))))))
    (tos-draw--start-timer (if seen 0.04 0.5))))

;;;###autoload
(defun tos-draw-toggle-animations ()
  "Have TempleOS's meshes stand still, or spin again.
This is for the current session; `tos-draw-animate' is the option."
  (interactive)
  (setq tos-draw-animate (not tos-draw-animate))
  (when tos-draw-animate
    ;; What was drawn meanwhile has one frame only.
    (dolist (buffer (buffer-list))
      (with-current-buffer buffer
        (when (derived-mode-p 'tos-draw-mode) (tos-draw--redraw)))))
  (tos-draw--start-timer 0.04)
  (message "Meshes %s" (if tos-draw-animate "spin" "stand still")))

;;;; Files and bins

(defun tos-draw--number (bytes at size)
  "Return the number of SIZE bytes that is AT there in BYTES, lowest byte first."
  (cl-loop for i below size sum (ash (aref bytes (+ at i)) (* 8 i))))

(defun tos-draw-expand (bytes)
  "Return the unibyte string BYTES, expanded if TempleOS has compressed it."
  (if (not (and (> (length bytes) 17)
                (= (tos-draw--number bytes 0 8) (length bytes))
                (<= 1 (aref bytes 16) 3)))
      bytes
    (pcase-let ((`(,output ,status ,errors) (tos-draw--call bytes "extract" "expand" "-")))
      (unless (eq status 0) (error "Can't expand it: %s" errors))
      (unless (= (length output) (tos-draw--number bytes 8 8))
        (error "Can't expand it: it is damaged"))
      output)))

(defun tos-draw-file-bytes (file)
  "Return what is in FILE, a unibyte string; that of a .Z file is expanded."
  (tos-draw-expand
   (with-temp-buffer
     (set-buffer-multibyte nil)
     (insert-file-contents-literally file)
     (buffer-string))))

(defun tos-draw-bins (bytes)
  "Return the bins in BYTES, a file of TempleOS, as a list of (NUM . DATA).
They are behind the text and a zero byte.  A bin can be a sprite, or other
data.  One that is cut off has what is there."
  (let ((at (if-let* ((end (string-search "\0" bytes))) (1+ end) (length bytes)))
        bins)
    (while (<= (+ at 16) (length bytes))
      (let ((end (min (length bytes) (+ at 16 (tos-draw--number bytes (+ at 8) 4)))))
        (push (cons (tos-draw--number bytes at 4) (substring bytes (+ at 16) end)) bins)
        (setq at end)))
    (nreverse bins)))

(defun tos-draw-file-bins (file)
  "Return the bins of FILE, as `tos-draw-bins' does."
  (tos-draw-bins (tos-draw-file-bytes file)))

(defun tos-draw--buffer-bytes ()
  "Return the bytes that the text of the current buffer was read from."
  (save-restriction
    (widen)
    (let ((text (buffer-substring-no-properties (point-min) (point-max)))
          (coding (or buffer-file-coding-system 'undecided)))
      (if (multibyte-string-p text)
          (encode-coding-string text (if (eq (coding-system-type coding) 'undecided)
                                         'cp437-unix
                                       coding)
                                t)
        text))))

(defun tos-draw-buffer-bins ()
  "Return the bins of the current buffer, as `tos-draw-bins' does."
  (tos-draw-bins (tos-draw-expand (tos-draw--buffer-bytes))))

(defun tos-draw--tree-p (directory)
  "Return non-nil if DIRECTORY is a TempleOS."
  (or (file-exists-p (expand-file-name "Kernel/KernelA.HH.Z" directory))
      (file-exists-p (expand-file-name "Kernel/KernelA.HH" directory))))

(defun tos-draw--trees (directory)
  "Return the folders to look in for what is on the drive C: of TempleOS.
They are the TempleOS that DIRECTORY is in, and the one of TOS."
  (delq nil
        (cons (locate-dominating-file directory #'tos-draw--tree-p)
              (when-let* ((program (ignore-errors (tos-draw--program)))
                          (folder (file-name-directory (file-truename program))))
                (mapcar (lambda (disk)
                          (let ((disk (expand-file-name disk folder)))
                            (and (file-directory-p disk) disk)))
                        '("disk/full" "disk/lite"
                          "../share/tos/disk/full" "../share/tos/disk/lite"))))))

(defun tos-draw--find-file (name directory)
  "Return the file that TempleOS calls NAME, or nil if it isn't there.
A name that says no more is one in DIRECTORY.  \"::/X\" and \"C:/X\" are in
a TempleOS, and so is \"~/X\", in its folder Home.  In TempleOS it makes no
difference whether NAME ends in .Z."
  (let ((case-fold-search nil)
        (bare (string-remove-suffix ".Z" name)))
    (pcase-let ((`(,folders . ,rest)
                 (cond ((string-match "\\`\\(?:\\(?:::\\|[Cc]:\\)/*\\|/+\\)" bare)
                        (cons (tos-draw--trees directory) (substring bare (match-end 0))))
                       ((string-match "\\`~/+" bare)
                        (cons (tos-draw--trees directory)
                              (concat "Home/" (substring bare (match-end 0)))))
                       ((string-match "\\`[A-Za-z]:" bare) nil) ; another drive
                       (t (cons (list directory) bare)))))
      (cl-loop for folder in folders
               thereis (cl-loop for end in '("" ".Z")
                                for file = (expand-file-name (concat rest end) folder)
                                thereis (and (file-regular-p file) file))))))

(defun tos-draw--text (bytes)
  "Return the text in BYTES, a file of TempleOS."
  (decode-coding-string (substring bytes 0 (string-search "\0" bytes)) 'cp437-unix))

(defun tos-draw--tags (bytes)
  "Return the tags of the bins in BYTES, a file of TempleOS: ((TAG . NUM) ...).
They are in its text, as in $SP,\"TAG\",BI=NUM$."
  (let ((text (tos-draw--text bytes))
        (case-fold-search nil)
        (start 0) tags)
    (while (string-match
            "\\$[A-Z][A-Z][-+A-Z]*,\\(?:A=\\)?\"\\([^\"$\n]*\\)\"[^$\n]*\\<BI=\\([0-9]+\\)" text start)
      (setq start (match-end 0))
      (push (cons (match-string 1 text) (string-to-number (match-string 2 text))) tags))
    (nreverse tags)))

(defun tos-draw-bin-pointer (pointer &optional directory)
  "Return the data of the bin that POINTER is for, or nil if it isn't there.
POINTER is what a document has as BP=\"...\": \"FILE,NUM\", or \"FILE,TAG\"
with the tag of the command in FILE that shows the bin.  FILE is a name as
in TempleOS; it can be relative to DIRECTORY, or else to the current one."
  (when (string-match "\\`\\(.+\\),\\([^,]+\\)\\'" pointer)
    (let ((which (match-string 2 pointer)))
      (when-let* ((file (tos-draw--find-file (match-string 1 pointer)
                                             (or directory default-directory)))
                  (time (file-attribute-modification-time (file-attributes file))))
        (let ((known (gethash file tos-draw--files)))
          (unless (equal time (car known))
            (setq known (cons time (tos-draw-file-bytes file)))
            (puthash file known tos-draw--files))
          (let ((num (if (string-match-p "\\`[0-9]+\\'" which) (string-to-number which)
                       (cdr (assoc which (tos-draw--tags (cdr known)))))))
            (cdr (assq num (tos-draw-bins (cdr known))))))))))

;;;; Buffers with pictures

(defvar-local tos-draw--scale nil
  "The scale of the pictures in the current buffer, or nil: one that fits.")

(defvar-local tos-draw--show nil
  "The function that writes the text and the pictures of the current buffer.")

(defvar-local tos-draw--subject nil
  "What the current buffer shows: a list (KIND DATA NAME), or a file.")

(defvar-keymap tos-draw-mode-map
  :doc "Keymap of `tos-draw-mode', and of the modes for one and more pictures."
  "=" #'tos-draw-zoom-in
  "+" #'tos-draw-zoom-in                ; the one that texts name
  "-" #'tos-draw-zoom-out
  "w" #'tos-draw-write
  "<remap> <write-file>" #'tos-draw-write)

(define-derived-mode tos-draw-mode special-mode "TOS Draw"
  "The mode of buffers with pictures of TempleOS."
  :interactive nil
  (buffer-disable-undo)
  (setq-local revert-buffer-function (lambda (&rest _) (tos-draw--redraw))))

(defun tos-draw--redraw ()
  "Write the current buffer again."
  (let ((line (line-number-at-pos))
        (inhibit-read-only t))
    (tos-draw-stop-animations)
    (with-silent-modifications
      (erase-buffer)
      (set-buffer-multibyte t)
      (condition-case err
          (funcall tos-draw--show)
        (error (insert (error-message-string err) "\n"))))
    (set-buffer-modified-p nil)
    (goto-char (point-min))
    (forward-line (1- line))))

(defun tos-draw--count (n what)
  "Return text about N things that are called WHAT."
  (format "%d %s%s" n what (if (= n 1) "" "s")))

(defun tos-draw--size (result scale)
  "Return the size of RESULT, in pixels of TempleOS, as text.
It was drawn SCALE times as large."
  (format "%d×%d pixels" (/ (plist-get result :width) scale) (/ (plist-get result :height) scale)))

(defun tos-draw--insert (result scale)
  "Insert the picture of RESULT, drawn SCALE times as large, or say why not."
  (cond ((plist-get result :error)
         (insert (propertize (concat "It can't be drawn: " (plist-get result :error))
                             'face 'shadow)))
        ((tos-draw-displayable-p)
         (let ((image (tos-draw-image result))
               (place (point-marker)))
           (insert-image image "[picture]")
           (tos-draw-start-animation image result place)))
        (t (insert (propertize (format "[a picture of %s; only a graphical frame can show it]"
                                       (tos-draw--size result scale))
                               'face 'shadow)))))

(defun tos-draw--render-here (kind data largest)
  "Draw DATA, of KIND, for the current buffer.
If it has no scale yet, it gets one: LARGEST, or less if the picture
wouldn't fit in the window."
  (let* ((scale (or tos-draw--scale largest))
         (result (apply #'tos-draw-render-one kind data (tos-draw-options scale))))
    (when-let* (((not tos-draw--scale))
                ((tos-draw-displayable-p))
                (width (plist-get result :width))
                (window (or (get-buffer-window) (selected-window)))
                (fits (max 1 (floor (min (/ (* scale (window-body-width window t)) 1.0 width)
                                         (/ (* scale (- (window-body-height window t)
                                                        (* 10 (frame-char-height))))
                                            1.0 (plist-get result :height))))))
                ((< fits scale)))
      (setq scale fits
            result (apply #'tos-draw-render-one kind data (tos-draw-options scale))))
    (setq tos-draw--scale scale)
    result))

(defun tos-draw-zoom-in (&optional n)
  "Draw the pictures of this buffer larger.
Each pixel gets N more pixels in each direction, or one more."
  (interactive "p" tos-draw-mode)
  (setq tos-draw--scale (max 1 (min 64 (+ (or tos-draw--scale 1) (or n 1)))))
  (tos-draw--redraw))

(defun tos-draw-zoom-out (&optional n)
  "Draw the pictures of this buffer smaller.
Each pixel gets N pixels less in each direction, or one less."
  (interactive "p" tos-draw-mode)
  (tos-draw-zoom-in (- (or n 1))))

(defun tos-draw--picture-here ()
  "Return the picture of this buffer or at point: a list (KIND DATA NAME)."
  (or (get-text-property (point) 'tos-draw--subject)
      (and (listp tos-draw--subject) tos-draw--subject)
      (user-error "There is no picture here")))

(defun tos-draw-write (file)
  "Write the picture of this buffer, or that at point, to FILE.
Its name ends in .png, or in .gif, in which a mesh spins.  The picture is
as large as here, and has no background."
  (interactive
   (list (pcase-let* ((`(,kind ,data ,name) (tos-draw--picture-here))
                      (now (apply #'tos-draw-render-one kind data (tos-draw-options tos-draw--scale))))
           (read-file-name "Write the picture to (.png or .gif): " nil nil nil
                           (format "%s.%s" (replace-regexp-in-string "[^-_.[:alnum:]]+" "-" name)
                                   (or (plist-get now :type) "png")))))
   tos-draw-mode)
  (pcase-let ((`(,kind ,data . ,_) (tos-draw--picture-here))
              (type (downcase (or (file-name-extension file) ""))))
    (unless (member type '("png" "gif")) (user-error "The name has to end in .png or .gif"))
    (let ((result (tos-draw-render-one kind data "--scale" (number-to-string tos-draw--scale)
                                       "--format" type))
          (coding-system-for-write 'no-conversion))
      (when (plist-get result :error) (user-error "It can't be drawn: %s" (plist-get result :error)))
      (write-region (plist-get result :data) nil file nil nil nil t))))

;;;; One sprite

(defvar-keymap tos-draw-view-mode-map
  :doc "Keymap of `tos-draw-view-mode'."
  :parent tos-draw-mode-map)

(define-derived-mode tos-draw-view-mode tos-draw-mode "TOS Sprite"
  "One sprite of TempleOS, and what it is made of.

\\{tos-draw-view-mode-map}"
  :interactive nil
  (setq tos-draw--show #'tos-draw--show-sprite))

(defun tos-draw--elements (result)
  "Return text about the elements that the sprite of RESULT is made of."
  (mapconcat (pcase-lambda (`(,name . ,count)) (if (= count 1) name (format "%s ×%d" name count)))
             (plist-get result :types) ", "))

(defun tos-draw--show-sprite ()
  "Write the picture of a sprite, and what it is made of."
  (pcase-let* ((`(,kind ,data ,name) tos-draw--subject)
               (result (tos-draw--render-here kind data (* 2 (tos-draw--default-scale))))
               (scale tos-draw--scale))
    (insert (propertize name 'face 'bold) "\n\n")
    (tos-draw--insert result scale)
    (insert "\n\n")
    (unless (plist-get result :error)
      (insert (format "%s, each drawn %d×%d\n" (tos-draw--size result scale) scale scale)
              (format "The origin is %d from the left and %d from the top\n"
                      (- (plist-get result :x0)) (- (plist-get result :y0)))
              (format "%s, %s: %s\n" (tos-draw--count (length data) "byte")
                      (tos-draw--count (plist-get result :elements) "element")
                      (tos-draw--elements result)))
      (when (plist-get result :mesh)
        (insert (format "Its mesh has %d vertices and %d triangles\n"
                        (plist-get result :vertices) (plist-get result :triangles))))
      (unless (plist-get result :complete) (insert "It has no end: the data is damaged\n")))
    (insert (substitute-command-keys "
\\<tos-draw-view-mode-map>\\[tos-draw-zoom-in] and \\[tos-draw-zoom-out] zoom, \\[tos-draw-write] \
writes it to a file, \\[quit-window] quits.\n"))))

(defun tos-draw--bin-at-point ()
  "Return the sprite of the command at point, such as $SP,\"<1>\",BI=1$, or nil.
It is a list (DATA NAME)."
  (let ((at (point))
        (case-fold-search nil)
        command)
    (save-excursion
      (forward-line 0)
      (while (and (not command) (re-search-forward "\\$[A-Z][A-Z]\\>[^$\n]*\\$" (pos-eol) t))
        (when (<= (match-beginning 0) at (match-end 0)) (setq command (match-string-no-properties 0)))))
    (when command
      (or (and (string-match "\\<BP=\"\\([^\"]+\\)\"" command)
               (let ((pointer (match-string 1 command)))
                 (when-let* ((data (tos-draw-bin-pointer pointer))) (list data pointer))))
          (and (string-match "\\<BI=\\([0-9]+\\)" command)
               (tos-draw--bin (tos-draw-buffer-bins) (string-to-number (match-string 1 command))
                              (buffer-name)))))))

(defun tos-draw--bin (bins num where)
  "Return the bin NUM of BINS as a list (DATA NAME); it is in the file WHERE."
  (when-let* ((bin (assq num bins)))
    (list (cdr bin) (format "%s, bin %d" where num))))

(defun tos-draw--read-bin ()
  "Return the sprite at point, or ask for one of the current buffer."
  (or (tos-draw--bin-at-point)
      (let* ((bins (or (tos-draw-buffer-bins)
                       (user-error "This buffer has no sprites; `tos-draw-file' shows those of a file")))
             (nums (mapcar (lambda (bin) (number-to-string (car bin))) bins))
             (num (if (cdr nums) (completing-read (format-prompt "Show bin" (car nums)) nums nil t nil nil (car nums))
                    (car nums))))
        (tos-draw--bin bins (string-to-number num) (buffer-name)))))

;;;###autoload
(defun tos-draw-view (data &optional name)
  "Show the sprite DATA, a unibyte string, large, and what it is made of.
NAME is shown above it.  Interactively, it is the sprite of the command at
point, such as $SP,\"<1>\",BI=1$, or one of the buffer that you choose."
  (interactive (tos-draw--read-bin))
  (let ((buffer (get-buffer-create "*tos-draw*")))
    (pop-to-buffer buffer)              ; first, to know how much room there is
    (tos-draw-view-mode)
    (setq tos-draw--subject (list "sprite" data (or name "A sprite")))
    (tos-draw--redraw)
    buffer))

;;;; All sprites of a file

(defvar-keymap tos-draw-file-mode-map
  :doc "Keymap of `tos-draw-file-mode'."
  :parent tos-draw-mode-map
  "RET" #'tos-draw-view-here
  "n"   #'tos-draw-next
  "p"   #'tos-draw-previous)

(define-derived-mode tos-draw-file-mode tos-draw-mode "TOS Sprites"
  "The sprites in a file of TempleOS.
\\<tos-draw-file-mode-map>\\[tos-draw-view-here] shows the one at point large.

\\{tos-draw-file-mode-map}"
  :interactive nil
  (setq tos-draw--show #'tos-draw--show-file))

(defun tos-draw--show-file ()
  "Write the pictures of all bins of a file."
  (unless tos-draw--scale (setq tos-draw--scale (tos-draw--default-scale)))
  (let* ((file tos-draw--subject)
         (name (file-name-nondirectory file))
         (bytes (tos-draw-file-bytes file))
         (bins (tos-draw-bins bytes))
         (tags (tos-draw--tags bytes))
         (options (tos-draw-options tos-draw--scale)))
    (insert (propertize (abbreviate-file-name file) 'face 'bold)
            (if bins (concat ": " (tos-draw--count (length bins) "bin") "\n\n")
              "\n\nIt has no sprites or other data.\n"))
    (cl-loop
     for (num . data) in bins
     for result in (tos-draw-render (mapcar (lambda (bin) (cons "sprite" (cons (cdr bin) options))) bins))
     for tag = (car (rassq num tags))
     for start = (point)
     do
     (insert-text-button (format "Bin %d" num)
                         'follow-link t 'help-echo "Show it large"
                         'action (lambda (button)
                                   (goto-char (button-start button))
                                   (tos-draw-view-here)))
     (insert (if (member tag (list nil "" (format "<%d>" num))) "" (format " %S" tag))
             "  " (tos-draw--count (length data) "byte"))
     (unless (plist-get result :error)
       (insert "  " (tos-draw--size result tos-draw--scale) "  " (tos-draw--elements result)
               (if (plist-get result :complete) "" "  (damaged: it has no end)")))
     (insert "\n")
     (tos-draw--insert result tos-draw--scale)
     (insert "\n\n")
     (put-text-property start (point) 'tos-draw--subject
                        (list "sprite" data (format "%s, bin %d" name num))))))

(defun tos-draw-view-here ()
  "Show the sprite at point large."
  (interactive nil tos-draw-file-mode)
  (pcase-let ((`(,_ ,data ,name) (tos-draw--picture-here)))
    (tos-draw-view data name)))

(defun tos-draw-next (&optional n)
  "Go to the next sprite, or N sprites on."
  (interactive "p" tos-draw-file-mode)
  (forward-button (or n 1)))

(defun tos-draw-previous (&optional n)
  "Go to the previous sprite, or N sprites back."
  (interactive "p" tos-draw-file-mode)
  (forward-button (- (or n 1))))

;;;###autoload
(defun tos-draw-file (file)
  "Show all sprites that are in FILE, a document or a source of TempleOS.
It can be a compressed file, .Z.  A .GR file is shown in `tos-draw-gr-mode'."
  (interactive
   (list (let ((default (or (and (derived-mode-p 'dired-mode) (dired-get-filename nil t))
                            buffer-file-name)))
           (read-file-name (format-prompt "Show the sprites of" (and default (file-name-nondirectory default)))
                           nil default t))))
  (setq file (expand-file-name file))
  (if (tos-draw--gr-file-p file)
      (progn
        (find-file file)
        (unless (derived-mode-p 'tos-draw-gr-mode) (tos-draw-gr-mode)))
    (pop-to-buffer (get-buffer-create (format "*tos-draw %s*" (file-name-nondirectory file))))
    (tos-draw-file-mode)
    (setq tos-draw--subject file
          default-directory (file-name-directory file))
    (tos-draw--redraw))
  (current-buffer))

;;;; .GR files

;; These are here as they are for the autoloads, so that a .GR file finds
;; its mode, and .GR.Z its bytes, before this file is loaded.
;;;###autoload
(progn
  (defun tos-draw--gr-file-p (&optional file)
    "Return non-nil if FILE, or that of the current buffer, is a .GR file.
These letters are capitals, as in TempleOS."
    (let ((case-fold-search nil)
          (file (or file buffer-file-name)))
      (and file (string-match-p "\\.GR\\(?:\\.Z\\)?\\'" file))))
  (add-to-list 'magic-fallback-mode-alist '(tos-draw--gr-file-p . tos-draw-gr-mode) t)
  (defun tos-draw-file-handler (operation &rest arguments)
    "Do OPERATION, `insert-file-contents', with ARGUMENTS.
Emacs takes each .Z file for one of compress(1).  A .GR.Z file isn't, so
that it couldn't be visited: here it is read as it is."
    (let* ((inhibit-file-name-handlers
            (cons 'tos-draw-file-handler
                  (and (eq inhibit-file-name-operation operation) inhibit-file-name-handlers)))
           (inhibit-file-name-operation operation)
           (file (expand-file-name (car arguments))))
      (when (and (tos-draw--gr-file-p file)
                 (eq (find-file-name-handler file operation) 'jka-compr-handler))
        (push 'jka-compr-handler inhibit-file-name-handlers))
      (apply operation arguments)))
  (put 'tos-draw-file-handler 'operations '(insert-file-contents))
  ;; Of two that match, Emacs takes the one whose match begins later.
  (add-to-list 'file-name-handler-alist '("Z\\'" . tos-draw-file-handler)))

(defvar-keymap tos-draw-gr-mode-map
  :doc "Keymap of `tos-draw-gr-mode'."
  :parent tos-draw-mode-map)

;;;###autoload
(define-derived-mode tos-draw-gr-mode tos-draw-mode "TOS Picture"
  "A picture of TempleOS: a .GR file, or .GR.Z, which is compressed.
The file isn't changed.

\\{tos-draw-gr-mode-map}"
  (let ((file buffer-file-name)
        (bytes (unless (tos-draw--visits-p) (tos-draw--buffer-bytes))))
    (setq tos-draw--show (lambda () (tos-draw--show-gr bytes)))
    (add-hook 'write-contents-functions (lambda () (tos-draw--dont-save file)) nil t))
  (add-hook 'change-major-mode-hook #'tos-draw--put-back nil t)
  (tos-draw--redraw)
  (goto-char (point-min)))

(defun tos-draw--dont-save (file)
  "Don't write the text of this buffer to a file: it shows the picture in FILE."
  (when (and file (not (equal file buffer-file-name)))
    ;; `write-file' has given it another name, and taken off some of the mode.
    (set-visited-file-name file t)
    (tos-draw-gr-mode))
  (user-error "This buffer shows a picture and isn't saved"))

(defun tos-draw--visits-p ()
  "Return non-nil if the current buffer visits a file that is there."
  (and buffer-file-name (file-exists-p buffer-file-name)))

(defun tos-draw--put-back ()
  "Put the bytes of the file back into the buffer, as it gets another mode."
  (when (tos-draw--visits-p)
    (tos-draw-stop-animations)
    (let ((inhibit-read-only t))
      (with-silent-modifications
        (erase-buffer)
        (set-buffer-multibyte nil)
        (insert-file-contents-literally buffer-file-name)))
    (setq buffer-file-coding-system 'no-conversion)))

(defun tos-draw--show-gr (bytes)
  "Write the picture of the .GR file that the buffer visits.
BYTES are those of the buffer, if it had no file."
  (let* ((data (if (and bytes (not (tos-draw--visits-p))) (tos-draw-expand bytes)
                 (set-visited-file-modtime)
                 (tos-draw-file-bytes buffer-file-name)))
         (name (if buffer-file-name (file-name-nondirectory buffer-file-name) (buffer-name)))
         (result (tos-draw--render-here "gr" data (tos-draw--default-scale))))
    (setq tos-draw--subject (list "gr" data name))
    (insert (propertize name 'face 'bold) "\n\n")
    (tos-draw--insert result tos-draw--scale)
    (insert "\n\n")
    (unless (plist-get result :error)
      (insert (format "%d×%d pixels, each drawn %d×%d; %s\n" (plist-get result :picture-width)
                      (plist-get result :picture-height) tos-draw--scale tos-draw--scale
                      (tos-draw--count (length data) "byte"))))
    (insert (substitute-command-keys "
\\<tos-draw-gr-mode-map>\\[tos-draw-zoom-in] and \\[tos-draw-zoom-out] zoom, \\[tos-draw-write] \
writes a PNG file, \\[quit-window] quits.\n"))))

(defun tos-draw-unload-function ()
  "Take what this file has added to Emacs's lists out of them again."
  (when (timerp tos-draw--timer) (cancel-timer tos-draw--timer))
  (setq file-name-handler-alist (rassq-delete-all 'tos-draw-file-handler file-name-handler-alist)
        magic-fallback-mode-alist (rassq-delete-all 'tos-draw-gr-mode magic-fallback-mode-alist))
  nil)

(provide 'tos-draw)
;;; tos-draw.el ends here
