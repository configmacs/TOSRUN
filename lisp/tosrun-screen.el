;;; tosrun-screen.el --- The TempleOS screen of TOSRUN in an Emacs buffer  -*- lexical-binding: t; -*-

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
;; Author: Claude (Anthropic) <noreply@anthropic.com>
;; Author: Jeremy Eaken (BooBite) <boobite@tuta.com>
;;
;; Released into the Public Domain as of 2026.

;;; Commentary:

;; TOSRUN runs TempleOS on Linux.  This package shows the screen of a TOSRUN in
;; an Emacs buffer, and sends the keyboard and the mouse back to it.
;;
;;   M-x tosrun-screen            start TempleOS in a buffer
;;   M-x tosrun-screen-attach     show one that runs already (tosrun --list)
;;
;; Who gets the keys?  There are three states; the mode line shows the
;; one that a screen is in, and a click there changes it.
;;
;; TempleOS keys, at the start.  Keys without Control and Meta go to
;;   TempleOS: letters, arrows, <escape>, <f1> and so on, whatever minor
;;   modes and modal editing packages make of them elsewhere.  A key is
;;   down in TempleOS for as long as you hold it, and so are Shift,
;;   Control and Alt, so games can be played.  Keys with Control or Meta
;;   that Emacs has a use for work as everywhere: C-x, C-h, M-x, window
;;   commands, leader keys.  TempleOS gets those that nothing is bound
;;   to, or only a command for editing text (see
;;   `tosrun-screen-passthrough-commands').
;;
;; Emacs keys, with C-c C-e.  All key bindings work as in other buffers,
;;   those of modal editing packages as well.  Evil, God mode, Xah Fly
;;   Keys, Boon and Meow go to their command state along with it, where
;;   TempleOS gets no keys; the key that goes back to typing there, such
;;   as i in Evil, gives them back to TempleOS, and so does another
;;   C-c C-e.  Without such a package, TempleOS gets the keys that nothing
;;   is bound to.
;;
;; All keys, with C-c C-k.  TempleOS gets every key but C-M-e, which goes
;;   back to the first state.
;;
;; Also: C-c C-q sends the next key to TempleOS, whatever it is; C-c C-c
;; sends C-c; C-c C-w is TempleOS's Windows key, for its menu; C-c C-v
;; shows more or less of TempleOS's canvas (see `tosrun-screen-view').
;; To keep a plain key for Emacs, bind it in `tosrun-screen-mode-map', or
;; name it in `tosrun-screen-emacs-keys' if it is bound already.
;;
;; Emacs is not told when a key comes up.  On X (and in an Emacs for X
;; under Wayland) TOSRUN asks the X server.  Elsewhere a key is down for a
;; moment, and then as long as it repeats.
;;
;; The protocol is described in source/host/front.c of TOSRUN.

;;; Code:

(require 'seq)
(require 'subr-x)

(defgroup tosrun-screen nil
  "The TempleOS screen of TOSRUN in an Emacs buffer."
  :group 'applications
  :prefix "tosrun-screen-")

(defcustom tosrun-screen-program nil
  "The TOSRUN program.
If nil, it is the one that TOSRUN's build.sh makes, in the folder above
that of this file, or else the \"tosrun\" in the variable `exec-path'."
  :type '(choice (const :tag "Find it" nil) file))

(defcustom tosrun-screen-arguments nil
  "More command-line arguments for a TOSRUN that `tosrun-screen' starts."
  :type '(repeat string))

(defcustom tosrun-screen-view nil
  "The part of TempleOS's canvas that a screen shows.
The canvas has no end; TempleOS's own screen is the 640x480 pixels
from (0,0), and programs can draw beside it.  This is one of:
nil           TempleOS's screen;
`fit'         that, and as much around it as the window has room for;
\(X Y W H)     the W by H pixels from (X,Y).
\\[tosrun-screen-set-view] changes it for one screen."
  :type '(choice (const :tag "TempleOS's screen" nil)
                 (const :tag "As much as the window has room for" fit)
                 (list :tag "Pixels" (integer :tag "X") (integer :tag "Y")
                       (integer :tag "Width") (integer :tag "Height"))))

(defcustom tosrun-screen-scale 'fit
  "Size of the picture.
`fit' is as large as the window allows, `fit-integer' the largest whole
multiple of its pixels that fits, and a number is that many times its size."
  :type '(choice (const :tag "As large as fits" fit)
                 (const :tag "Whole multiple that fits" fit-integer)
                 number))

(defcustom tosrun-screen-passthrough-commands
  '(self-insert-command newline electric-newline-and-maybe-indent
    delete-backward-char backward-delete-char-untabify delete-forward-char
    delete-char kill-line open-line transpose-chars quoted-insert
    indent-for-tab-command overwrite-mode
    previous-line next-line forward-char backward-char left-char right-char
    move-beginning-of-line move-end-of-line beginning-of-line end-of-line
    scroll-up-command scroll-down-command recenter-top-bottom
    left-word right-word forward-word backward-word
    beginning-of-buffer end-of-buffer backward-paragraph forward-paragraph
    isearch-forward isearch-backward
    evil-ret evil-copy-from-above evil-copy-from-below
    evil-shift-left-line evil-shift-right-line evil-delete-backward-word
    evil-delete-backward-char-and-join evil-paste-last-insertion
    evil-paste-from-register evil-insert-digraph
    evil-complete-next evil-complete-previous
    evil-complete-next-line evil-complete-previous-line)
  "Commands whose keys go to TempleOS, with and without Control.
They edit text, or move in it, which is of no use in a screen."
  :type '(repeat function))

(defcustom tosrun-screen-emacs-keys nil
  "Keys that Emacs keeps in the state where TempleOS gets plain keys.
For example (\"<f12>\")."
  :type '(repeat key))

(defcustom tosrun-screen-passthrough-keys nil
  "Keys that TempleOS gets although Emacs has a use for them.
That is so in the state where TempleOS gets plain keys.  Each is written as
for `kbd', in a list of strings."
  :type '(repeat key))

(defcustom tosrun-screen-hide-pointer t
  "If non-nil hide the mouse pointer over the screen.
TempleOS draws a pointer of its own.  This needs Emacs 29 or later
on X; it works by making the busy (hourglass) pointer invisible
while a screen buffer exists, so the busy pointer is not shown then."
  :type 'boolean)

;;;; State, all buffer-local in the screen buffer

(defvar-local tosrun-screen--server nil "The process listening on the socket.")
(defvar-local tosrun-screen--connection nil "The connection from TOSRUN.")
(defvar-local tosrun-screen--process nil "The TOSRUN process.")
(defvar-local tosrun-screen--attached nil
  "Non-nil if TOSRUN runs on without this screen.")
(defvar-local tosrun-screen--socket nil "The socket file.")
(defvar-local tosrun-screen--pending "" "Bytes from TOSRUN not used yet.")
(defvar-local tosrun-screen--frame nil "The PNG data of the last frame.")
(defvar-local tosrun-screen--size '(640 . 480)
  "The (WIDTH . HEIGHT) of the last frame.")
(defvar-local tosrun-screen--image nil "The image shown.")
(defvar-local tosrun-screen--scale 1.0 "The scale of the image shown.")
(defvar-local tosrun-screen--margin '(0 . 0)
  "The (X . Y) margin in pixels that centers the image shown.")
(defvar-local tosrun-screen--layout nil
  "The (WIDTH . HEIGHT) of the window the image was laid out for.")
(defvar-local tosrun-screen--buttons 0 "Mouse buttons held, as TOSRUN bits.")
(defvar-local tosrun-screen--mouse-at '(0 . 0) "Where the mouse was last.")
(defvar-local tosrun-screen--keys 'temple
  "Who gets the keys: `temple', `emacs' or `all'.")
(defvar-local tosrun-screen--commanding 'unknown
  "Whether plain keys were a modal package's before the current command.")
(defvar-local tosrun-screen--keyboard (list nil)
  "What TOSRUN was last told of the keyboard: (HERE . DISPLAY).")

(defun tosrun-screen--live-p ()
  "Return non-nil if TOSRUN shows its screen in the current buffer."
  (process-live-p tosrun-screen--connection))

(defun tosrun-screen--buffers ()
  "Return the live screen buffers."
  (seq-filter (lambda (buffer)
                (eq (buffer-local-value 'major-mode buffer) 'tosrun-screen-mode))
              (buffer-list)))

(defun tosrun-screen--send (format &rest args)
  "Send TOSRUN a line, FORMAT with ARGS."
  (when (tosrun-screen--live-p)
    (process-send-string tosrun-screen--connection
                         (concat (apply #'format format args) "\n"))))

;;;; Frames

(defun tosrun-screen--window ()
  "Return a window showing the current buffer, or nil."
  (get-buffer-window (current-buffer) t))

(defun tosrun-screen--window-size ()
  "Return the (WIDTH . HEIGHT) in pixels the image may use in its window.
Emacs clips whatever reaches into the last character width of a
line (fringe or not), so that much is left out of the width."
  (when-let* ((window (tosrun-screen--window)))
    (cons (- (window-body-width window t)
             (frame-char-width (window-frame window)))
          (- (window-body-height window t) 2))))

(defun tosrun-screen--compute-scale (room)
  "Return the scale for a picture in ROOM, a (WIDTH . HEIGHT) or nil."
  (cond ((numberp tosrun-screen-scale) (float tosrun-screen-scale))
        ((not room) tosrun-screen--scale)
        (t (let ((s (min (/ (float (car room)) (car tosrun-screen--size))
                         (/ (float (cdr room)) (cdr tosrun-screen--size)))))
             (if (eq tosrun-screen-scale 'fit-integer)
                 (float (max 1 (floor s)))
               (max 0.1 s))))))

(defun tosrun-screen--compute-margin (room)
  "Return the (X . Y) margin that centers the image in ROOM."
  (if (not room)
      tosrun-screen--margin
    (cons (max 0 (/ (- (car room) (ceiling (* (car tosrun-screen--size)
                                              tosrun-screen--scale)))
                    2))
          (max 0 (/ (- (cdr room) (ceiling (* (cdr tosrun-screen--size)
                                              tosrun-screen--scale)))
                    2)))))

(defun tosrun-screen--pointer-shape ()
  "Return the mouse pointer shape to use over the screen."
  (if tosrun-screen-hide-pointer 'hourglass 'arrow))

(defun tosrun-screen--png-size (png)
  "Return the (WIDTH . HEIGHT) that the header of PNG, a string, tells."
  (let ((number (lambda (at)
                  (seq-reduce (lambda (n byte) (+ (* n 256) byte))
                              (substring png at (+ at 4)) 0))))
    (cons (funcall number 16) (funcall number 20))))

(defun tosrun-screen--show ()
  "Show the last frame in the current buffer, centered in its window."
  (let ((old tosrun-screen--image)
        (room (tosrun-screen--window-size)))
    (setq tosrun-screen--layout room)
    (when tosrun-screen--frame
      (setq tosrun-screen--size (tosrun-screen--png-size tosrun-screen--frame)
            tosrun-screen--scale (tosrun-screen--compute-scale room)
            tosrun-screen--margin (tosrun-screen--compute-margin room)
            tosrun-screen--image (create-image tosrun-screen--frame 'png t
                                            ;; Only a vertical margin: a
                                            ;; side margin makes Emacs clip
                                            ;; the right of the image.
                                            :margin (cons 0 (cdr tosrun-screen--margin))
                                            :scale tosrun-screen--scale
                                            :transform-smoothing nil
                                            :pointer (tosrun-screen--pointer-shape))))
    ;; One character, the image; the left margin is a `line-prefix'
    ;; space (none when 0: even a zero-width one clips the image).
    (with-silent-modifications
      (unless (= (buffer-size) 1)
        (erase-buffer)
        (insert " "))
      (set-text-properties
       (point-min) (point-max)
       `(,@(when tosrun-screen--image `(display ,tosrun-screen--image))
         ,@(when-let* ((map (tosrun-screen--keymap))) `(keymap ,map))
         ,@(when (> (car tosrun-screen--margin) 0)
             `(line-prefix (space :width (,(car tosrun-screen--margin))))))))
    (goto-char (point-min))
    (when cursor-type (setq cursor-type nil))     ; some modes set it now and then
    (when (and old (not (eq old tosrun-screen--image)))
      (image-flush old))))

(defun tosrun-screen--filter (process data)
  "Take DATA from the TOSRUN connection PROCESS; show the newest frame."
  (let ((buffer (process-get process 'tosrun-screen-buffer)))
    (when (buffer-live-p buffer)
      (with-current-buffer buffer
        (let ((bytes (if (string-empty-p tosrun-screen--pending) data
                       (concat tosrun-screen--pending data)))
              (frame nil)
              (start 0))
          (while (when-let* ((nl (string-search "\n" bytes start))
                             (len (and (eq (aref bytes start) ?F)
                                       (string-to-number
                                        (substring bytes (+ start 2) nl))))
                             ((<= (+ nl 1 len) (length bytes))))
                   (setq frame (cons (1+ nl) (+ nl 1 len))
                         start (+ nl 1 len))))
          (when frame
            (setq tosrun-screen--frame (substring bytes (car frame) (cdr frame))))
          (setq tosrun-screen--pending (substring bytes start))
          (when frame (tosrun-screen--show)))))))

(defun tosrun-screen--resize (_frame)
  "Fit and center the image again when a screen's window changes size."
  (dolist (buffer (tosrun-screen--buffers))
    (with-current-buffer buffer
      (when-let* ((room (tosrun-screen--window-size)))
        (unless (equal tosrun-screen--layout room)
          (tosrun-screen--show)
          (when (eq tosrun-screen-view 'fit) (tosrun-screen--send-view)))))))

(defun tosrun-screen--send-view ()
  "Tell TOSRUN what to show: `tosrun-screen-view'."
  (pcase tosrun-screen-view
    ('nil (tosrun-screen--send "v 0 0 640 480"))
    ('fit (when-let* ((room (tosrun-screen--window-size)))
            (tosrun-screen--send "f %d %d" (car room) (cdr room))))
    (`(,x ,y ,w ,h) (tosrun-screen--send "v %d %d %d %d" x y w h))))

(defun tosrun-screen-set-view (view)
  "Show another part of TempleOS's canvas in this screen.
VIEW is as in the variable `tosrun-screen-view'.  Interactively, type it
as X,Y,W,H, or \"fit\", or nothing for TempleOS's screen."
  (interactive
   (list (let ((s (string-trim (read-string "View (X,Y,W,H, fit, or nothing for the screen): "))))
           (cond ((string-empty-p s) nil)
                 ((string= s "fit") 'fit)
                 ((string-match-p "\\`-?[0-9]+\\(?:[, ]+-?[0-9]+\\)\\{3\\}\\'" s)
                  (mapcar #'string-to-number (split-string s "[, ]+")))
                 (t (user-error "Not a view: %s" s))))))
  (setq-local tosrun-screen-view view)
  (tosrun-screen--send-view))

;;;; Keys

(defconst tosrun-screen--function-keys
  '(escape return tab backspace delete insert home end prior next
    up down left right print scroll-lock pause menu
    f1 f2 f3 f4 f5 f6 f7 f8 f9 f10 f11 f12
    kp-0 kp-1 kp-2 kp-3 kp-4 kp-5 kp-6 kp-7 kp-8 kp-9 kp-decimal
    kp-home kp-left kp-up kp-right kp-down kp-prior kp-next kp-end kp-begin
    kp-insert kp-delete kp-enter kp-add kp-subtract kp-multiply kp-divide)
  "Function keys that TOSRUN knows, by the names it knows them by.")

(defun tosrun-screen--key-words (event)
  "Return what TOSRUN calls the key of EVENT, \"NAME MODIFIERS\", or nil."
  (let* ((modifiers (event-modifiers event))
         (base (event-basic-type event))
         (name (pcase event
                 (27 "escape")          ; C-[
                 (127 "backspace")
                 ('backtab (push 'shift modifiers) "tab")
                 ('deletechar "delete")
                 (_ (cond ((eq base ?\s) "space")
                          ((and (integerp base) (< 32 base 127)) (string base))
                          ((memq base tosrun-screen--function-keys)
                           (symbol-name base)))))))
    (when name
      (concat name " "
              (if (memq event '(27 127)) "-"
                (concat (and (memq 'control modifiers) "C")
                        (and (memq 'meta modifiers) "M")
                        (and (memq 'shift modifiers) "S")
                        (unless (seq-intersection modifiers '(control meta shift))
                          "-")))))))

(defun tosrun-screen-input ()
  "Send the event that ran this command to TempleOS."
  (interactive)
  ;; As it was typed, before Emacs made RET of <return>.
  (let* ((keys (this-single-command-raw-keys))
         (event (aref keys (1- (length keys)))))
    (if (consp event)
        (tosrun-screen--mouse event)
      (when-let* ((words (tosrun-screen--key-words event)))
        (tosrun-screen--send "h %s" words)))))

(defun tosrun-screen-send-literal (event)
  "Send the next key EVENT to TempleOS, whatever Emacs binds it to."
  (interactive (list (let ((inhibit-quit t))
                       (prog1 (read-event "TempleOS key: ")
                         (setq quit-flag nil)))))
  (when-let* ((words (tosrun-screen--key-words event)))
    (if (string-match-p "\\`. " words)
        (tosrun-screen--send "c %d %s" (aref words 0) (substring words 2))
      (tosrun-screen--send "n %s" words))))

(defun tosrun-screen-send-control-c ()
  "Send Control-C to TempleOS, which copies there."
  (interactive)
  (tosrun-screen--send "c %d C" ?c))

(defun tosrun-screen-menu ()
  "Press the Windows key in TempleOS, which opens its pull-down menu."
  (interactive)
  (tosrun-screen--send "n super -"))

;;;; Whose key is it?
;;
;; In the states where TempleOS comes first, the image has a `keymap'
;; text property.  Emacs looks there before it looks in the maps of
;; minor modes, and in those of modal editing packages.  A key that
;; Emacs may want is bound to a menu item with a filter, which gives way
;; when it does; Emacs then goes on to its other maps.

(defvar tosrun-screen-mode-map)

(defvar tosrun-screen--asking nil
  "Non-nil while finding out what a key does without TempleOS.")

(defun tosrun-screen--spare-p (key)
  "Return non-nil if Emacs has no use for KEY, a vector, in a screen.
Nothing is bound to it, or only a command for editing text."
  (let* ((tosrun-screen--asking t)
         (binding (key-binding key nil t)))
    (or (null binding) (numberp binding)
        (memq binding '(undefined ignore))
        (and (symbolp binding)
             (memq binding tosrun-screen-passthrough-commands)
             (not (memq 'meta (event-modifiers (aref key 0))))))))

(defun tosrun-screen--temple-p (key)
  "Return non-nil if TempleOS gets KEY in the state `temple'."
  (cond ((let ((tosrun-screen--asking t))
           (or (lookup-key tosrun-screen-mode-map key)
               (seq-some (lambda (k) (equal (key-parse k) key))
                         tosrun-screen-emacs-keys)))
         nil)
        ((seq-some (lambda (k) (equal (key-parse k) key))
                   tosrun-screen-passthrough-keys))
        ((or (memq (aref key 0) '(9 13 127))
             (null (seq-intersection (event-modifiers (aref key 0))
                                     '(control meta shift)))
             (characterp (aref key 0)))
         ;; A plain key.  C-i and C-m are the characters 9 and 13, which
         ;; in Emacs are TAB and RET, and no use here either.
         (or (not (characterp (aref key 0))) (<= 32 (aref key 0))
             (tosrun-screen--spare-p key)))
        (t (tosrun-screen--spare-p key))))

(defun tosrun-screen--left-p (key)
  "Return non-nil if TempleOS gets KEY in the state `emacs'."
  (and (not (tosrun-screen--commanding-p))
       (tosrun-screen--spare-p key)))

(defun tosrun-screen--give-way (key predicate)
  "Return a binding of KEY to `tosrun-screen-input' while PREDICATE holds for KEY."
  `(menu-item "" tosrun-screen-input
              :filter ,(lambda (command)
                         (and (not tosrun-screen--asking)
                              (funcall predicate key)
                              command))))

(defun tosrun-screen--bind-keys (map bases binding)
  "Bind in MAP the keys of BASES, with all modifiers that TempleOS knows.
BINDING is called with each key, a vector, and returns what to bind."
  (dolist (modifiers '(() (shift) (control) (meta) (control meta) (control shift)
                       (meta shift) (control meta shift)))
    (dolist (base bases)
      (unless (and (integerp base) modifiers
                   (or (<= ?A base ?Z)
                       (eq base ?\[)    ; C-[ is the prefix for Meta
                       (equal modifiers '(shift))
                       (and (memq 'shift modifiers) (not (<= ?a base ?z)))))
        (let ((key (vector (event-convert-list (append modifiers (list base))))))
          (define-key map key (funcall binding key))))))
  map)

(defun tosrun-screen--bind-mouse (map)
  "Bind the mouse in MAP to `tosrun-screen-input'."
  (dolist (n '(1 2 3 8 9))
    (dolist (kind '("down-mouse-" "mouse-" "drag-mouse-" "double-down-mouse-"
                    "double-mouse-" "double-drag-mouse-" "triple-down-mouse-"
                    "triple-mouse-" "triple-drag-mouse-"))
      (define-key map (vector (intern (format "%s%d" kind n)))
                  #'tosrun-screen-input)))
  (dolist (k '(mouse-movement wheel-up wheel-down mouse-4 mouse-5
               double-wheel-up double-wheel-down triple-wheel-up triple-wheel-down))
    (define-key map (vector k) #'tosrun-screen-input))
  map)

(defun tosrun-screen--bind-commands (map)
  "Bind the commands of this package in MAP."
  (define-key map (kbd "C-c C-e") #'tosrun-screen-keys-emacs)
  (define-key map (kbd "C-c C-j") #'tosrun-screen-keys-temple)
  (define-key map (kbd "C-c C-k") #'tosrun-screen-keys-all)
  (define-key map (kbd "C-c C-q") #'tosrun-screen-send-literal)
  (define-key map (kbd "C-c C-c") #'tosrun-screen-send-control-c)
  (define-key map (kbd "C-c C-w") #'tosrun-screen-menu)
  (define-key map (kbd "C-c C-v") #'tosrun-screen-set-view)
  map)

(defvar tosrun-screen-mode-map
  (let ((map (make-sparse-keymap)))
    (define-key map [remap self-insert-command]
                `(menu-item "" tosrun-screen-input
                            :filter ,(lambda (command)
                                       (and (not (tosrun-screen--commanding-p))
                                            command))))
    ;; Those that Emacs turns into others, such as <return> into RET, are
    ;; bound as what they become: a mode may bind only that.
    (tosrun-screen--bind-keys
     map (append (number-sequence 32 126) '(9 13 127 deletechar)
                 (seq-remove (lambda (key)
                               (or (memq key '(return tab backspace delete))
                                   (string-prefix-p "kp-" (symbol-name key))))
                             tosrun-screen--function-keys))
     (lambda (key) (tosrun-screen--give-way key #'tosrun-screen--left-p)))
    (tosrun-screen--bind-mouse map)
    (tosrun-screen--bind-commands map))
  "Keymap of `tosrun-screen-mode'.
What you bind here, Emacs keeps, except in the state where TempleOS
gets all keys.")

(defvar tosrun-screen-temple-map
  (let ((map (make-sparse-keymap)))
    (tosrun-screen--bind-keys map (append (number-sequence 32 126)
                                       '(backtab) tosrun-screen--function-keys)
                           (lambda (key) (tosrun-screen--give-way key #'tosrun-screen--temple-p)))
    (tosrun-screen--bind-mouse map)
    (tosrun-screen--bind-commands map))
  "Keymap of the image while TempleOS gets plain keys.")

(defvar tosrun-screen-all-map
  (let ((map (make-sparse-keymap)))
    (tosrun-screen--bind-keys map (append (number-sequence 32 126)
                                       '(backtab) tosrun-screen--function-keys)
                           (lambda (_key) #'tosrun-screen-input))
    (tosrun-screen--bind-mouse map)
    (define-key map (kbd "C-M-e") #'tosrun-screen-keys-temple)
    map)
  "Keymap of the image while TempleOS gets all keys.")

(defvar tosrun-screen-mouse-map
  (tosrun-screen--bind-mouse (make-sparse-keymap))
  "Keymap of the image while Emacs gets the keys: only the mouse.")

(defun tosrun-screen--keymap ()
  "Return the keymap that the image should have now, or nil."
  (when (tosrun-screen--live-p)
    (pcase tosrun-screen--keys
      ('temple tosrun-screen-temple-map)
      ('all tosrun-screen-all-map)
      (_ tosrun-screen-mouse-map))))

;;;; The three states, and modal editing

(defvar evil-state)

(defvar tosrun-screen-modal-packages
  `((evil-local-mode
     ,(lambda () (not (memq evil-state '(insert emacs))))
     evil-normal-state evil-insert-state)
    (god-local-mode
     ,(lambda () t) ignore ,(lambda () (god-local-mode -1)))
    (god-global-mode
     ignore ,(lambda () (god-local-mode 1)) ignore)
    (boon-local-mode
     ,(lambda () (bound-and-true-p boon-command-state))
     boon-set-command-state boon-set-special-state)
    (meow-mode
     ,(lambda () (not (bound-and-true-p meow-insert-mode)))
     ,(lambda () (meow--switch-state 'normal))
     ,(lambda () (meow--switch-state 'insert)))
    (xah-fly-keys
     ,(lambda () (not (bound-and-true-p xah-fly-insert-state-p)))
     xah-fly-command-mode-activate xah-fly-insert-mode-activate "xah-fly-"))
  "Modal editing packages that the states of a screen go along with.
Each element is a list (VARIABLE COMMANDING-P COMMAND INSERT PREFIX).
The package is in use in the current buffer if VARIABLE is non-nil.
Then COMMANDING-P returns non-nil if plain keys are commands; COMMAND
and INSERT are functions that go to the state where they are, and to
the one where they are not.  PREFIX is for a package with one state for
all buffers: the start of the names of its commands.")

(declare-function god-local-mode "ext:god-mode")
(declare-function meow--switch-state "ext:meow-util")

(defun tosrun-screen--modal-package ()
  "Return the element of `tosrun-screen-modal-packages' in use here, or nil."
  (seq-find (lambda (package)
              (and (boundp (car package)) (symbol-value (car package))))
            tosrun-screen-modal-packages))

(defun tosrun-screen--commanding-p ()
  "Return t if a modal editing package takes plain keys as commands."
  (when-let* ((package (tosrun-screen--modal-package)))
    (and (funcall (nth 1 package)) t)))

(defvar tosrun-screen--borrowed nil
  "The function that gives the state common to all buffers back, or nil.")

(defun tosrun-screen--borrow ()
  "Have a modal package with one state for all buffers type in a screen.
When another buffer has the keyboard, it takes commands again."
  (with-current-buffer (window-buffer (selected-window))
    (if (and (derived-mode-p 'tosrun-screen-mode) (tosrun-screen--live-p)
             (not (eq tosrun-screen--keys 'emacs)))
        (when-let* ((package (tosrun-screen--modal-package))
                    ((nth 4 package))
                    ((tosrun-screen--commanding-p)))
          (setq tosrun-screen--borrowed (nth 2 package))
          (funcall (nth 3 package)))
      (when (and tosrun-screen--borrowed (not (window-minibuffer-p)))
        (funcall (prog1 tosrun-screen--borrowed
                   (setq tosrun-screen--borrowed nil)))))))

(defun tosrun-screen--set-keys (keys)
  "Go to the state KEYS: `temple', `emacs' or `all'."
  (unless (eq tosrun-screen--keys keys)
    (setq tosrun-screen--keys keys)
    (tosrun-screen--show)
    ;; A key that is down now is not meant for TempleOS.
    (setcar tosrun-screen--keyboard nil)
    (tosrun-screen--update-keyboard)
    (force-mode-line-update)))

(defun tosrun-screen--go (keys)
  "Go to the state KEYS, and take the modal editing package along."
  (when-let* ((package (tosrun-screen--modal-package)))
    (when (xor (eq keys 'emacs) (tosrun-screen--commanding-p))
      (funcall (nth (if (eq keys 'emacs) 2 3) package))
      (setq tosrun-screen--borrowed nil)))
  (setq tosrun-screen--commanding (tosrun-screen--commanding-p))
  (tosrun-screen--set-keys keys))

(defun tosrun-screen-keys-emacs ()
  "Have all key bindings of Emacs work in this screen, modal ones too.
TempleOS gets only what is left.  In this state already, give the
plain keys back to TempleOS."
  (interactive)
  (if (eq tosrun-screen--keys 'emacs)
      (tosrun-screen-keys-temple)
    (tosrun-screen--go 'emacs)
    (message "Emacs keys; %s goes back to TempleOS"
             (substitute-command-keys "\\[tosrun-screen-keys-emacs]"))))

(defun tosrun-screen-keys-temple ()
  "Send plain keys to TempleOS; Emacs keeps those with Control and Meta."
  (interactive)
  (tosrun-screen--go 'temple)
  (message "TempleOS keys; %s for Emacs keys, %s for all"
           (substitute-command-keys "\\[tosrun-screen-keys-emacs]")
           (substitute-command-keys "\\[tosrun-screen-keys-all]")))

(defun tosrun-screen-keys-all ()
  "Send all keys to TempleOS but C-M-e, which ends that."
  (interactive)
  (tosrun-screen--go 'all)
  (message "All keys go to TempleOS; C-M-e ends that"))

(defun tosrun-screen-keys-next (event)
  "Go to the next state of the screen whose mode line EVENT clicked on."
  (interactive "e")
  (with-selected-window (posn-window (event-start event))
    (pcase tosrun-screen--keys
      ('temple (tosrun-screen-keys-emacs))
      ('emacs (tosrun-screen-keys-all))
      (_ (tosrun-screen-keys-temple)))))

(defun tosrun-screen--pre-command ()
  "Note whether plain keys are a modal package's, before a command."
  (setq tosrun-screen--commanding (tosrun-screen--commanding-p)))

(defun tosrun-screen--post-command ()
  "Follow a command that changed the state of a modal package."
  (let ((commanding (tosrun-screen--commanding-p))
        (prefix (nth 4 (tosrun-screen--modal-package))))
    ;; This runs without the one above, too, when a command loop starts.
    (unless (memq tosrun-screen--commanding (list commanding 'unknown))
      ;; A state of all buffers changes for others, too: Xah Fly Keys
      ;; takes commands after each use of the minibuffer.
      (if (or (null prefix)
              (and (symbolp this-command)
                   (string-prefix-p prefix (symbol-name this-command))))
          (tosrun-screen--set-keys (if commanding 'emacs 'temple))
        (tosrun-screen--borrow))))
  (setq tosrun-screen--commanding 'unknown
        cursor-type nil))

(defvar tosrun-screen--mode-line-map
  (let ((map (make-sparse-keymap)))
    (define-key map [mode-line mouse-1] #'tosrun-screen-keys-next)
    map))

(defun tosrun-screen--mode-line ()
  "Return what the mode line says after the name of the mode."
  (if (not (tosrun-screen--live-p))
      (if (process-live-p tosrun-screen--process) ":start" ":ended")
    (concat " "
            (propertize (pcase tosrun-screen--keys
                          ('temple "[TempleOS keys]")
                          ('all "[all keys: C-M-e]")
                          (_ "[Emacs keys]"))
                        'help-echo "mouse-1: who gets the keys"
                        'mouse-face 'mode-line-highlight
                        'local-map tosrun-screen--mode-line-map))))

;;;; Which screen has the keyboard

(defun tosrun-screen--update-keyboard (&rest _)
  "Tell each TOSRUN whether the keyboard is at its screen, if that changed."
  (let* ((window (selected-window))
         (frame (window-frame window))
         (display (and (eq (framep frame) 'x) (frame-parameter frame 'display))))
    (dolist (buffer (tosrun-screen--buffers))
      (with-current-buffer buffer
        (let ((here (and (eq (window-buffer window) buffer)
                         (frame-focus-state frame)
                         t)))
          (when (tosrun-screen--live-p)
            (when (and here display (not (equal display (cdr tosrun-screen--keyboard))))
              (tosrun-screen--send "x %s %s" display (or (getenv "XAUTHORITY") "-"))
              (setcdr tosrun-screen--keyboard display))
            (unless (eq here (car tosrun-screen--keyboard))
              (tosrun-screen--send "k %d" (if here 1 0))
              (setcar tosrun-screen--keyboard here))))))
    (tosrun-screen--borrow)))

;;;; The mouse

(defun tosrun-screen--button-bit (event)
  "Return the TOSRUN bit of the mouse button of EVENT, or 0."
  (pcase (event-basic-type event)
    ('mouse-1 1) ('mouse-3 2) ('mouse-2 4) ('mouse-8 8) ('mouse-9 16) (_ 0)))

(defun tosrun-screen--mouse-xy (event)
  "Return the pixel (X . Y) of the picture that the mouse EVENT is at, or nil."
  (let ((posn (event-end event)))
    (when (and (windowp (posn-window posn))
               (eq (window-buffer (posn-window posn)) (current-buffer))
               (not (posn-area posn)))
      ;; Window coordinates less the centering margin: this works on
      ;; the image, on its margin and below it alike.
      (when-let* ((xy (posn-x-y posn)))
        (cons (floor (- (car xy) (car tosrun-screen--margin)) tosrun-screen--scale)
              (floor (- (cdr xy) (cdr tosrun-screen--margin))
                     tosrun-screen--scale))))))

(defun tosrun-screen--mouse (event)
  "Send the mouse EVENT to TOSRUN."
  (let ((modifiers (event-modifiers event))
        (window (posn-window (event-start event))))
    ;; A click in a screen that is not selected also selects it.
    (when (and (memq 'down modifiers) (window-live-p window)
               (not (eq window (selected-window))))
      (select-window window))
    (when (derived-mode-p 'tosrun-screen-mode)
      (pcase (event-basic-type event)
        ((or 'wheel-up 'mouse-4) (tosrun-screen--send "w -1"))
        ((or 'wheel-down 'mouse-5) (tosrun-screen--send "w 1"))
        (_
         (let ((bit (tosrun-screen--button-bit event)))
           (setq tosrun-screen--buttons
                 (if (memq 'down modifiers)
                     (logior tosrun-screen--buttons bit)
                   (logand tosrun-screen--buttons (lognot bit)))
                 ;; A button can come up outside of the screen.
                 tosrun-screen--mouse-at (or (tosrun-screen--mouse-xy event)
                                          tosrun-screen--mouse-at))
           (tosrun-screen--send "m %d %d %d" (car tosrun-screen--mouse-at)
                             (cdr tosrun-screen--mouse-at) tosrun-screen--buttons)))))))

;;;; The mouse pointer

(defvar tosrun-screen--saved-hourglass 'unset
  "`x-hourglass-pointer-shape' before a screen hid the pointer.")

(defvar x-hourglass-pointer-shape)
(defvar x-pointer-invisible)

(defun tosrun-screen--refresh-pointers ()
  "Make every graphic frame build its pointers again."
  (dolist (frame (frame-list))
    (when (and (memq (framep frame) '(x w32 ns pgtk haiku))
               (frame-parameter frame 'mouse-color))
      (modify-frame-parameters
       frame `((mouse-color . ,(frame-parameter frame 'mouse-color)))))))

(defun tosrun-screen--pointer (hide)
  "HIDE the pointer over screens, or show it again if HIDE is nil."
  (when (and (boundp 'x-pointer-invisible) (boundp 'x-hourglass-pointer-shape))
    (cond ((and hide (eq tosrun-screen--saved-hourglass 'unset))
           (setq tosrun-screen--saved-hourglass x-hourglass-pointer-shape
                 x-hourglass-pointer-shape x-pointer-invisible)
           (tosrun-screen--refresh-pointers))
          ((and (not hide) (not (eq tosrun-screen--saved-hourglass 'unset)))
           (setq x-hourglass-pointer-shape tosrun-screen--saved-hourglass
                 tosrun-screen--saved-hourglass 'unset)
           (tosrun-screen--refresh-pointers)))))

;;;; The buffer and the processes

(define-derived-mode tosrun-screen-mode nil "TOSRUN"
  "The TempleOS screen of TOSRUN.  Keys and the mouse go to TempleOS.
\\<tosrun-screen-mode-map>
There are three states.  At the start, TempleOS gets the keys without
Control and Meta, and Emacs keeps those with them that it has a use for.
\\[tosrun-screen-keys-emacs] is for Emacs keys: all key bindings work, also those of modal
editing packages; it goes back, too.  \\[tosrun-screen-keys-all] is for all keys: TempleOS
gets every key but \\<tosrun-screen-all-map>\\[tosrun-screen-keys-temple], which goes back.
\\<tosrun-screen-mode-map>
\\[tosrun-screen-send-literal] sends the next key to TempleOS, whatever it is.

\\{tosrun-screen-mode-map}"
  (setq buffer-read-only t
        cursor-type nil
        truncate-lines t
        left-fringe-width 0
        right-fringe-width 0)
  (buffer-disable-undo)                 ; it would keep all the frames
  (setq-local track-mouse t
              mouse-fine-grained-tracking t
              show-trailing-whitespace nil
              display-line-numbers nil
              global-hl-line-mode nil
              line-spacing nil
              mode-line-process '(:eval (tosrun-screen--mode-line)))
  (dolist (state '(default normal insert visual replace operator motion emacs))
    (set (make-local-variable
          (intern (format (if (eq state 'default) "evil-%s-cursor"
                            "evil-%s-state-cursor")
                          state)))
         '(nil)))                       ; no cursor
  (when tosrun-screen-hide-pointer (tosrun-screen--pointer t))
  (add-hook 'kill-emacs-hook #'tosrun-screen--exit)
  (add-hook 'window-size-change-functions #'tosrun-screen--resize)
  (add-hook 'window-buffer-change-functions #'tosrun-screen--update-keyboard)
  (add-hook 'window-selection-change-functions #'tosrun-screen--update-keyboard)
  (add-function :after after-focus-change-function #'tosrun-screen--update-keyboard)
  (add-hook 'pre-command-hook #'tosrun-screen--pre-command nil t)
  (add-hook 'post-command-hook #'tosrun-screen--post-command 90 t)
  (add-hook 'kill-buffer-hook #'tosrun-screen--cleanup nil t)
  (add-hook 'change-major-mode-hook #'tosrun-screen--cleanup nil t)
  (tosrun-screen--show))

;; Other packages leave the keys of such buffers alone.
(put 'tosrun-screen-mode 'mode-class 'special)

(declare-function evil-set-initial-state "ext:evil-core")
(declare-function evil-set-command-property "ext:evil-common")
(with-eval-after-load 'evil
  (evil-set-initial-state 'tosrun-screen-mode 'insert)
  ;; Evil records what is typed, to do it again.
  (evil-set-command-property 'tosrun-screen-input :repeat 'ignore))

;; The socket is only for one TOSRUN to connect, once.
(defun tosrun-screen--hang-up ()
  "Listen no longer for a TOSRUN, and remove the socket."
  (when (process-live-p tosrun-screen--server)
    (delete-process tosrun-screen--server))
  (when (and tosrun-screen--socket (file-exists-p tosrun-screen--socket))
    (delete-file tosrun-screen--socket)))

(defun tosrun-screen--exit ()
  "Leave no sockets behind when Emacs ends: it kills no buffers then."
  (dolist (buffer (tosrun-screen--buffers))
    (with-current-buffer buffer (tosrun-screen--hang-up))))

(defun tosrun-screen--cleanup ()
  "Let go of TOSRUN, or stop it if it was started for the current buffer."
  (unless tosrun-screen--attached
    (tosrun-screen--send "q")
    (when (process-live-p tosrun-screen--process)
      (let ((process tosrun-screen--process))
        (run-at-time 2 nil (lambda ()
                             (when (process-live-p process)
                               (kill-process process)))))))
  (when (process-live-p tosrun-screen--connection)
    (delete-process tosrun-screen--connection))
  (tosrun-screen--hang-up)
  (when tosrun-screen--borrowed
    (funcall (prog1 tosrun-screen--borrowed (setq tosrun-screen--borrowed nil))))
  (unless (remq (current-buffer) (tosrun-screen--buffers))
    (tosrun-screen--pointer nil)
    (remove-hook 'kill-emacs-hook #'tosrun-screen--exit)
    (remove-hook 'window-size-change-functions #'tosrun-screen--resize)
    (remove-hook 'window-buffer-change-functions #'tosrun-screen--update-keyboard)
    (remove-hook 'window-selection-change-functions #'tosrun-screen--update-keyboard)
    (remove-function after-focus-change-function #'tosrun-screen--update-keyboard)))

(defun tosrun-screen--connected (process event)
  "Take note that TOSRUN connected or went away: PROCESS had EVENT."
  (let ((buffer (process-get process 'tosrun-screen-buffer)))
    (when (buffer-live-p buffer)
      (with-current-buffer buffer
        (cond
         ((string-prefix-p "open" event)
          (setq tosrun-screen--connection process
                tosrun-screen--keyboard (list nil))
          (tosrun-screen--hang-up)         ; one TOSRUN is enough
          (when tosrun-screen-view (tosrun-screen--send-view))
          (tosrun-screen--update-keyboard)
          (when (eq (window-buffer) buffer)
            (message "TempleOS keys; %s for Emacs keys, %s for all"
                     (substitute-command-keys "\\[tosrun-screen-keys-emacs]")
                     (substitute-command-keys "\\[tosrun-screen-keys-all]"))))
         ((and (eq process tosrun-screen--connection) (not (process-live-p process)))
          (tosrun-screen--show)            ; without its keymap
          (message "The TempleOS screen %s closed" (buffer-name))))
        (force-mode-line-update)))))

(defun tosrun-screen--open (command name attach)
  "Run COMMAND, a list, to have a TOSRUN show its screen in a new buffer.
NAME is the buffer's name.  If ATTACH is non-nil, that TOSRUN runs already
and COMMAND ends once it has connected.  Return the buffer."
  (let* ((buffer (generate-new-buffer name))
         (log (get-buffer-create (format "%s log" (buffer-name buffer))))
         (socket (make-temp-name
                  (expand-file-name "tosrun-screen-" temporary-file-directory))))
    (with-current-buffer log (erase-buffer))
    (condition-case err
        (with-current-buffer buffer
          (tosrun-screen-mode)
          (setq tosrun-screen--socket socket
                tosrun-screen--attached attach
                tosrun-screen--server
                (make-network-process
                 :name "tosrun-screen-server"
                 :server t
                 :family 'local
                 :service socket
                 :coding 'binary
                 :noquery t
                 :filter #'tosrun-screen--filter
                 :sentinel #'tosrun-screen--connected
                 :plist (list 'tosrun-screen-buffer buffer))
                tosrun-screen--process
                (make-process
                 :name "tosrun-screen"
                 :buffer log
                 :connection-type 'pipe
                 :noquery t
                 :command (append command (list "--emacs-socket" socket))
                 :sentinel
                 (lambda (process event)
                   (unless (or (process-live-p process)
                               (and attach (zerop (process-exit-status process))))
                     (message "TempleOS ended: %s"
                              (tosrun-screen--last-words log (string-trim event)))
                     (when (buffer-live-p buffer)
                       (with-current-buffer buffer
                         (tosrun-screen--hang-up)          ; none will come now
                         (force-mode-line-update))))))))
      (error                            ; no such program
       (kill-buffer buffer)
       (signal (car err) (cdr err))))
    (pop-to-buffer-same-window buffer)
    buffer))

(defun tosrun-screen--last-words (log event)
  "Return EVENT, with the last line of the buffer LOG if there is one."
  (let ((line (and (buffer-live-p log)
                   (with-current-buffer log
                     (goto-char (point-max))
                     (skip-chars-backward " \n")
                     (buffer-substring (line-beginning-position) (point))))))
    (if (and line (string-prefix-p "tosrun:" line)) (concat event ": " line) event)))

(defconst tosrun-screen--directory
  (file-name-directory (file-truename (or load-file-name buffer-file-name
                                          default-directory)))
  "The folder that this file is in.")

(defun tosrun-screen--program ()
  "Return the TOSRUN program."
  (let ((built (expand-file-name "../tosrun" tosrun-screen--directory)))
    (cond (tosrun-screen-program (expand-file-name tosrun-screen-program))
          ((and (file-regular-p built) (file-executable-p built)) built)
          ((executable-find "tosrun"))
          (t (user-error "Set `tosrun-screen-program' to the TOSRUN program first")))))

;;;###autoload
(defun tosrun-screen-start (command &optional name)
  "Run the TOSRUN COMMAND, a list of program and arguments, in a buffer.
--emacs-socket and its socket are added to COMMAND.  NAME is the
buffer name, *tosrun-screen* by default.  Return the buffer."
  (tosrun-screen--open command (or name "*tosrun-screen*") nil))

;;;###autoload
(defun tosrun-screen (&optional arguments)
  "Start the TempleOS desktop of TOSRUN in a buffer.
With a prefix argument, read more command-line ARGUMENTS first.
TOSRUN is `tosrun-screen-program'."
  (interactive
   (list (and current-prefix-arg
              (split-string-and-unquote
               (read-string "More TOSRUN arguments: ")))))
  (tosrun-screen-start (append (list (tosrun-screen--program))
                            tosrun-screen-arguments arguments)))

(defun tosrun-screen--instances ()
  "Return the TOSRUN instances that run, a list of (ID WHAT-IT-RUNS)."
  (mapcar (lambda (line)
            (let ((words (split-string line)))
              (list (car words) (string-join (nthcdr 4 words) " "))))
          (cdr (process-lines (tosrun-screen--program) "--list"))))

;;;###autoload
(defun tosrun-screen-attach (id)
  "Show the screen of the running TOSRUN instance ID in a buffer.
It goes on without the buffer.  TOSRUN makes the IDs, or its --id option;
\"tosrun --background\" starts an instance without a screen."
  (interactive
   (let* ((instances (or (tosrun-screen--instances)
                         (user-error "No TOSRUN runs; M-x tosrun-screen starts one")))
          (completion-extra-properties
           (list :annotation-function
                 (lambda (id) (concat "  " (cadr (assoc id instances)))))))
     (list (if (cdr instances)
               (completing-read "TOSRUN instance: " instances nil t)
             (caar instances)))))
  (tosrun-screen--open (list (tosrun-screen--program) "--to" id)
                    (format "*tosrun-screen %s*" id) t))

(provide 'tosrun-screen)
;;; tosrun-screen.el ends here
