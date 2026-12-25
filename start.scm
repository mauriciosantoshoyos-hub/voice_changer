#!/usr/bin/env -S guile --no-auto-compile -s
!#
;;; Get the newest Voice Changer, build it with Guix when something changed, and start it.
;;;
;;;   ./start.scm                  pull, build if needed, start
;;;   ./start.scm --rebuild        build again from nothing
;;;   ./start.scm -- --preset Narrator    arguments after -- go to the program
;;;
;;; Run from a checkout, it pulls that checkout. Copied anywhere else, it clones the repository
;;; into ~/src/voice_changer the first time and pulls it after that.
;;; The first build downloads the toolchain and SDL2; later starts are quick.

(use-modules (ice-9 match)
             (ice-9 format)
             (ice-9 ftw)
             (ice-9 threads)              ; current-processor-count
             (srfi srfi-1))

(define %repo-url "https://github.com/mauriciosantoshoyos-hub/voice_changer.git")

(define (say fmt . args)
  (apply format (current-error-port) fmt args))

(define (run . args)
  ;; Run a command and return whether it worked.
  (say "+ ~a~%" (string-join args " "))
  (eqv? 0 (status:exit-val (apply system* args))))

(define (run! . args)
  ;; Run a command, and stop the script when it fails.
  (unless (apply run args)
    (say "That failed. Nothing was started.~%")
    (exit 1)))

(define (script-dir)
  (dirname (canonicalize-path (or (current-filename) "."))))

(define (checkout-dir)
  ;; The repository to use: the one this script is in, or a clone in ~/src.
  (let ((here (script-dir)))
    (if (file-exists? (string-append here "/.git"))
        here
        (string-append (getenv "HOME") "/src/voice_changer"))))

(define (pull root)
  (if (file-exists? (string-append root "/.git"))
      ;; Offline or with local changes, keep going with what is there.
      (unless (run "git" "-C" root "pull" "--ff-only")
        (say "Couldn't pull; starting the version that is already here.~%"))
      (run! "git" "clone" %repo-url root)))

(define (newest-change path)
  ;; Time of the latest change to a file or anything in a folder; 0 when there is none.
  (if (file-exists? path)
      (file-system-fold (const #t)
                        (lambda (file st latest) (max latest (stat:mtime st)))
                        (lambda (dir st latest) latest)
                        (lambda (dir st latest) latest)
                        (lambda (file st latest) latest)
                        (lambda (file st errno latest) latest)
                        0
                        path)
      0))

(define (up-to-date? root bin)
  (and (file-exists? bin)
       (let ((built (stat:mtime (stat bin))))
         (every (lambda (name) (<= (newest-change (string-append root "/" name)) built))
                '("CMakeLists.txt" "guix.scm" "src" "third_party" "presets" "data")))))

(define (build root prefix)
  (let ((guix.scm (string-append root "/guix.scm"))
        (build-dir (string-append root "/.build-guix")))
    (define (in-guix . args)
      (apply run! "guix" "shell" "-D" "-f" guix.scm "make" "--" args))
    (in-guix "cmake" "-S" root "-B" build-dir "-DCMAKE_BUILD_TYPE=Release"
             (string-append "-DCMAKE_INSTALL_PREFIX=" prefix))
    (in-guix "cmake" "--build" build-dir "-j" (number->string (current-processor-count)))
    (in-guix "cmake" "--install" build-dir)))

(define (main args)
  (let* ((root (checkout-dir))
         (prefix (string-append root "/output"))
         (bin (string-append prefix "/bin/voice-changer"))
         (rebuild? (member "--rebuild" args))
         (program-args (match (member "--" args) ((_ . rest) rest) (_ '()))))
    (pull root)
    (when rebuild?
      (run "rm" "-rf" (string-append root "/.build-guix")))
    (when (or rebuild? (not (up-to-date? root bin)))
      (build root prefix)
      ;; Installing keeps the time of an unchanged binary, which would look out of date forever.
      (when (file-exists? bin) (utime bin)))
    (unless (file-exists? bin)
      (say "The build finished, but ~a is missing (SDL2 or OpenGL not found?)~%" bin)
      (exit 1))
    (say "+ ~a~{ ~a~}~%" bin program-args)
    (apply execl bin bin program-args)))

(main (cdr (command-line)))
