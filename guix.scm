;;; Guix package for Voice Changer. Use it with:
;;;   guix shell -D -f guix.scm     a shell with everything needed to build it
;;;   guix build -f guix.scm        build it
;;;   guix package -f guix.scm      install it
(use-modules (guix packages)
             (guix gexp)
             (guix git-download)
             (guix build-system cmake)
             ((guix licenses) #:prefix license:)
             (gnu packages audio)
             (gnu packages commencement)
             (gnu packages gl)
             (gnu packages linux)
             (gnu packages pkg-config)
             (gnu packages sdl)
             (gnu packages xorg))

(define %source-dir (dirname (current-filename)))

(define (maybe-git-predicate dir)
  (let ((pred (false-if-exception (git-predicate dir))))
    (or pred (const #t))))

(package
  (name "voice-changer")
  (version "0.1.0")
  (source (local-file %source-dir
                      "voice-changer-checkout"
                      #:recursive? #t
                      #:select? (maybe-git-predicate %source-dir)))
  (build-system cmake-build-system)
  (arguments
   (list #:build-type "Release"
         #:tests? #t))
  (native-inputs (list pkg-config gcc-toolchain))
  (inputs (list sdl2 mesa alsa-lib
                libx11 libxext libxrandr libxcursor libxi
                libxinerama libxxf86vm))
  (home-page "https://github.com/mauriciosantoshoyos-hub/voice_changer")
  (synopsis "Live voice changer with believable voices, monsters and robots")
  (description
   "Voice Changer takes the sound of a microphone and changes the voice in it while
you speak.  It moves pitch and formants separately, so the result sounds like another
person rather than a cartoon.  It comes with 20 male and 20 female presets and 80
monster and robot presets, saves presets of your own, records the microphone to a WAV
file and renders it again with any voice.")
  (license (list license:gpl3+
                 license:expat            ; Dear ImGui, nlohmann/json, doctest
                 license:silofl1.1)))     ; the Inter font
