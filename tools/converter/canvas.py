"""A canvas of Guar's own for one painting in the game, chosen by pack build.

pick() chooses one placed object: a painting or portrait (else a tapestry,
else a banner; by its model's name) inside an ordinary building (not an
interior that behaves like an exterior, as Mournhold's squares do). pack
build gives that one object a copy of its model whose canvas is this
picture (texture()), so every other copy of the model stays as it was.
The canvas is the model's texture named for what it is (or one no other
kind of model uses); if it had see-through texels, the picture keeps them,
so a ragged banner stays ragged. With GUAR_CANVAS=1 in the environment,
pack build says where it is.

The picture comes from the maintainer and isn't under the GPL. It's made
to look like an old painting on parchment (dark, sepia, with paper grain,
stains, folds and burnt edges) to sit among the game's own, and stored as a
DXT1 DDS (128x128, mipmaps).
"""

from __future__ import annotations

import base64
import zlib
from dataclasses import dataclass

from pack import normalize
from texture import (
    GX_TF_RGB5A3,
    GxTexture,
    convert,
    decode_gx_level,
    level_rgba,
    read_dds,
    read_gtx,
    rgba_level_to_16bit,
    write_gtx,
)

KEYWORDS = (("painting", "portrait"), ("tapestry",), ("banner",))
CANVAS_WORDS = ("paint", "portrait", "canvas", "tapestry", "banner")
NAME_CHARS = "0123456789abcdefghijklmnopqrstuvwxyz"

_DDS = (
    "RERTIHwAAAAHEAoAgAAAAIAAAAAAIAAAAAAAAAgAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAAAAACAAAAAEAAAARFhUMQAAAAAAAAAAAAAAAAAAAAAAAAAACBBAAAAAAAAAAAAAAAAAAAAAAAADKaEg"
    "ry0vK6VBAyn9/a8rpUEDKV9/6qBEMcIgV/++KKVBwiC9ry8qZ1qEOf2vqyomUqVBenrggKRBIzF4eOiAIzGBGH76"
    "6KDiKIEYVf/+qMIggRhV/6oAwiCBGFX/qgDCIIEY1f+qAEMxgRitrysKQzHiKN//+qACKeIofmqAAAMpoSB//6oK"
    "AymBGP//qgADKYEY/7+qAAMpwiD1/aoAAinCIO/qiAACKcIg3/+qoOIooiB/+qqgwiCBGOqqAADCIIEY//6qAMIg"
    "gRi/qwoAAynCIFVVryoDKaEgf//qgOIogRh//uqgwiCBGFXX/6rCIIEYva8rAsIooRirqooAIzHCIC8vLysmUmQ5"
    "9bUtLUdShEF/6qAAJlJkOVX+qoAGUoQ5tS8rqmdaBlIttS8ph2ImUl9/6qBmWoRBX/76qAVSIzFffvighEHCIF/+"
    "+qhDMcIgVf+qAEM5wiD//6oAhEHiKNX/qyqkQQMpvS8KAsVJIzF+enjoIzECKbqqKAClQSMxVf2rC8VBIynV/6oA"
    "pEEjMfWqoACEQSMxVf/qoGQ5IzFVV34oZDniKH//6gBDOeIo9f+qAGQ54ihXr6oARDniIFf++qAjMcIgv68KAEM5"
    "4ii/qwoCZDkjMVV/qKBDMeIoX3rgAAMxwiBf/6oAAzHCIL2rAgADMcIoX/6qqGM54ii9rysCR1JkOS0tLb2oYkdS"
    "9asLCahiBkp++uioRlrlSfX//4CHWgVSLy0prchqZ1r6qoutp2ImUt74oACHYgVKfnr+qGdahEFX/6oAZ1pjOVX/"
    "qgBGWmQ5Vf/6oAVSZDn9/6oABVKEQdXX3iDlUWM5fn766MRBIzHXvy8KZ1qEOf2/rwpGWsVJf+uiqAVSpUH/v6oK"
    "JlpkOX/+uoAGUoQ5Vf2qCEZahDlV/6oAR1qEOVX/6oAmUoQ5Vf+qoMVJIzF++uCghEEjMfX1qgDlSUM5/a2rA+VJ"
    "Qzl/6qoAxUkjMff/+qhjOSMxd/qgoCMxIzEAAAAAIzHiKOiooKCEQWM537+qKuVJhEEppfXVZ1qkQQIrLy0pe2da"
    "V/8LAglzRlpdf+qAh2IlUr+vqKiHYmZaq7q7qwlzp2LrqYsCKXtmWteqAgBNnMhqVV3/C26k6HJV1b+AbaSoalX7"
    "oIKrg6dqVaqqqEp7h2JV6IAoKnvlUV/6qgAJc6RB1f+qCil7Rlr9/a8A6HIGUl9+qqgIcyZaVf0rAil7h2JV6wIA"
    "CXNmWlX+qIBqe4di1a8rC4qDZ1pXevigyGrlSX/6oIDIauVJVf++CshqpUFV/+qgZ1rFSf2vqqBGWuVRa4AIogVS"
    "hEF6WPjohEFDOV9XX/pDOSMx/v5c/CMx4iiAAKCoZDlDMQKuq6qEQWM5Kv/V1YdiZDkvLS0tioPIaq0NDS3Liwlz"
    "f+jA6uhqRlpcWHjop2pmWu2tqS+Kg6dq7fU1S66sBVr/qir1r6yqi73/4ILPrAyU6q8JC66s7JPt9lhiTZxKe156"
    "7jhNnClz17/rio6sanvV/+rCLJwJc/e8KCBNnIqDV/qio+uT6HJf+qCoy5MIc9X3/rjLi0l77YkLD8uLCXN/6qjg"
    "ioPoai0vuviLgyl76Opie2qD6Gp//ioiq4voavWvCgDLi8hqV/v6qIuDRlpff74Ki4NGWrWDeF6oaqRBfvz+6gZS"
    "ZDl//qqAxUlDOVV++OBDMeIgoIDgeGQ5QzH+qiorZDlDMb/f/oBnWmM5LS0tLUp7qGIrLS01q4Poaur4Wl8pe4di"
    "f3rfLwyUZ2L1rQIgbZxGYmpqggCKi8RRrQkJD8+sx3Itl39/rqyHagAAK9XvtC2cT+qqjc+sDJTbWfsKz7QsnMeH"
    "AqrPtAycQUHjgq6siovycnKgbaRqg+PBweNNpMhyru7cXCycSYO6KzmdTaQIe7feXFgMlAh7oKCrrYqDCXN4cGDA"
    "SXvoaiI4nj7sk0l77emNKwyUioO/ra/gq4spe6ggiM/sk0p766epg2qDZ2JYWPjoyGomWl/+qqioYiZSf++KAEda"
    "QzF6enhYIzGBGOj4eHyEOSMxKS2rr6RBZDn/qyq7R1qkQS0tpa3pckZSK6+tvQhzZmKAeCiu65OHaq0DAq9NnEp7"
    "P96qA46kq4sKAyu3TZxmYra02PDrm4qLYEJ9VYqLRmJeXvqgrqxGYgm1VVVtpIdqAACrrW2kCHsCi6/1baToeoLq"
    "/9dtpKdyILr+Vk2kyHKgAiv9TaSnat6cqC7Lk2dqvpSU3CycJmL4+v7XKXtmaiqeXnqrg6dqqKqLDauL6Gq3v7oC"
    "LZzHaioC6n8snKdqYF636auLCXsxNA0qDJRqg4qCcurskwlzd//q8AlzRlqqqqh46GrlUeB4169HWmQ5Vn94eAMp"
    "gRh4eHh4ZDkjMQu/t7eEQWM5q//66yZSYzkrLS2tqGomWq1fL+ktnEZa9SkCC46kp2rXWOCAbqRGYgoqLzeOpAyU"
    "Vr4oCq6sh2piwIAAi4unaiqttbari+hy6IJfeuhyBVI4UHrgSYOkSS/+6bWri8RJqoott6uLJWL/9QKKaoNGYl5f"
    "WOgJeyZaKiqvp6uLRloOp+Xt7JMFUigv9X1KgwZaVlhf1auLJVr/VX8ALZSHarW16/jLi0ZigPpXX6uL5VG/L+ve"
    "LJynarqvvS9tpKuLlevDfgyUaoOoJi6rDJSGYqDoeNgpeyZSXtevAClziGLp4GBgZ1pDMXh4eHgDKYEYeHx8fGM5"
    "AikoKCq/pEFDOauvqy1GWkM5/9+XN02cxFFVVesL7JMFWim9tb6OpMuLgqsriW6k5VGe3nh6z6yriwqCg4GurAyU"
    "iqyut8uTh2q82HBgi4vIcroCf71Kg2ZiePjreGdi4jC6auioCXMjOayiiQ8peyVa1Ve1AOyTZmINLb/6aoPiKAqo"
    "cGAJc6RBij4bm0p7Jlq/qot3KntjOYqu+nuri0daAqMLqauLyGrYtyrX7JMmWr9v4Apqg6RJtb2+qE2cCXMNLaXv"
    "rqxJe3qAKqvLi2ZiCKp8XC2cRVq+t60LLJwJc/v6engJcyZS4HheXiZSIzF4enp64iiBGHh4XFwjMaEgKq+9vYRB"
    "IzEtrc0Dq4sjOdXVrQuurGZiDS0tp66s5VnceHBgjqyocgkDPylNpOVReHh4eM+sZmIDAwEBTaSKizyutBYtnOhy"
    "7ur4eGqLZmKLXy4HKXukSfr64HqLg6RJ978vCcuLRloKAvJ4y4sFWuB6ffWoasRJwmvXrshygRhgenpe6HKhIKPB"
    "o7oGUgMx9F335shyQznPjwm9yHJAEIuuvNiHamNBiraqgquLRloNv/XX7JOHYuAiCy1NnIdqiy/efm2kpmqL6HB7"
    "7JNlWv61LQlNnIqDCYrgeOyTZ1ro+n5+h2KlQej4fl7lSQMpeHh+fuIogRhcXnz4ZDmiILW1PS/mScIout4XN0p7"
    "pEEtLTqiLZwmWryY8HJNpCVaYmJqe8+0RmKtrQuLbaQlYnheeF7PrEZiCYkJCW6kp2quf6i67JMFWuhVfqgpe4NJ"
    "is/trodqY0GW36Urq4tGYgLiaXpKe0ZafP4pqyl7RmKdsqqKCXsFUlw4AIgJe+IoXviotkl7hEFrrWXOp2pjOV+q"
    "qsOHYgIxXXtvjSl7oSB6YvKap2pkQakJLtQJcyZaennookp7ZmIN3Z64q4tmYsLqf+8MlIZia+nj+uyLx2oJqyuv"
    "y4spc+CqgntJeyZS+Hh4XgZShEF4euj4pEEDKXr44OgjMaIgXnroqGQ54igti8tCJlLCKO3J6ePpcoRBg7v5/cyL"
    "5VFCa+tpq4ukSe19+/JtpOVRi+t7ewh74ijo/l9fLZzFSQkpCQHLi0ZioPyW3OhyJlroX+r/yHLiKCr+enpnYiMx"
    "/Lr5UQlz5VGvNQ0Ly4uoanXXLwLLi4di9a+o3iych2J1bcvL7JNgGLe3JyfskwIxvJwYmMhqoSCPJiQMp2pkOSX3"
    "qKIJc8IoHBg7L6uLwiheWHBg7JMjMauDg4HLi0ZavwkNL+yTJVr/fl5wCHNmWr4nNTXLiylz/QIC66qD6Gp6+H6q"
    "ioNnWlf+qoAJc+VJf/rqoEdahDlf/uiAxUkDKV/++qCEOeIo4jLQ8IdiAjFdX3Jih2LiKOv/3RVtpCZaqQMvL02k"
    "g0nY3PyuyHpDQXB6XuhjQaEgePz+uE2cZ2IBg4OCq4tmYtz89vanaoRB4HB4eAVawiDganp66HKBGPspLQ2ri4dq"
    "Daqiwi2cyHKqLwpq7JMFUqqoqlUMlMRJiqKqteuT4iglJYeu7JMjOdj6qv9Kg0Za/mh6Xwl7xEnfXurKSXukSY+v"
    "3nqKi6RJQEpv9YuL4iiBAaP+baSkSSootVVNnKdqQMCg6cuLBVK9v/74DJToav/9rS0MlEl7rSogAG2kioN66Pjq"
    "ioPIanz44ODpciZSeujg6EdSxUF+eHhYpUGhIKgo+HiHYiMxC4+JqUl7QzkPgnta7JNjQYvPzenHcuIwCi+11auT"
    "hEng4n5VJVpDOdgwHh8MlGqDgmJjcwh7xFGowHhWBVpDOeDw+FekSYEY6nh6fil7oSAJAwODKXtDOQAI4Ndqg8RR"
    "UJ6/vKuLoSiqAoJ/BVLCIDxoiQlKgwIxqIMJDWZihEE+l/9Y6HKkSSYvtqdqg0Zi7L2hoghzIzl48Pj4q4ukSbXt"
    "SWPocqEgvivqakqDhEm/uKqtDJxDQb97y4tpg4RBoKv19uyThmIrLa29DJSLgwCgur0snEp74Pr/V2qDh2Lg/v5f"
    "qGLFQYDo+F4GUiMxqOr6X4RBgRj4vPzcpEGhIACqv5UmWuIo4P5XV8hq4jDC4npaJloCMfevD72EQYEg/154+Mdy"
    "oSA1NTUly4vlUeBgenImWiIx+F1/4IRBoSCo8v9e4ihhGHD+np/IauIoYt63JWqDAjEtAgCgq4PlUfT42FJmYoEY"
    "enp66OVR4igJKauqaoOhICc3NbVupOVRVl548Idi5VH5u6AIaoOnalN5dVeHaqRBeHxY2CycZEFzUlJSBVKhIEBg"
    "aOjHckM5CSmpa22kZEEPDYmpTZxGWlxYWlope0ZaLS219YuDCHOCqovpioNnWuDg+n6HYoQ5oOj4fgZSAyno+l9X"
    "IzGBGKDo+n5kOYEYXFjYeGM5gRg1BYvrxUmBGP+fFTUFUqEg8PhcXmNB4iiramLpIzGBGKD/V39Jg8IoJS0tLYqD"
    "pElgeHh4BVqEQSCo61VkQaEgXOj+XqIgYRif11y+KXviKK2Jg6JKe0ZaulBrf4qDpElggi9VKXukSV/1XIJGWqEg"
    "quheAMhyoSAtLa/+baTFUeCgqq2ri6hqdfqogMhyJVrgc6Lqp2rFSdS2ri4snMEocnJ6eodqAjHvq1WgSoPBKHve"
    "L4Jqg6RJA6BeVwhzQznw+v39h2oFUi8l9f0pe0ZaAoL7Vehy5Unoel9f5UlDMeD4eHpDMeIoeHh4aMIggRj4+Hh4"
    "IzGBGGDACg4jMYEYX1XXPuVJgSAFiYOgQzmBGPzWV1YDMYEYgup9VYRBgRhX1ZU1qotjQa2tC4OnaiM5+l5YeKRJ"
    "gSCoqv9+4ihhGPj4/FXiIGEY3/+9GUp75Um5AYHJKXtjOfrqCiWHYkM5/1XugEl7AjELv7f/DJyDQQILv/UsnEM5"
    "Xljw4kmDAikJDS+vTZzocoqrr73Li4dqeqiggGqDZ2KXv+rAyHKhINiYuvgMnIdiAuNycil7ZEFYX29XJlpkOasl"
    "Lv2nasRJ/buioyl7Jlq9CwvXaoNmYn96Xi9qg+VRV1X/gKhiZDlXf3jghEHCIH56+vjCIIEYfl5eXuIogRguvt5a"
    "YzmBGCoqr/WEQYEY+N5eX0M5gRhaoy3VIzGBGFVWXF5mYoEYtaWtK0mDwSii4vp65VGhIKCg+ldkQYEY4Oh+V8Io"
    "gRhXXhU1AzFhEJoeHp8mWuIoQl6eOqdqoSC1a+DgZ2LiKOD9VeomWuIoI6vvVchyIzGvKwkLq4tnYmK6q7ope4NB"
    "/fpwgKuLxFELLy0t65Nqg+f4gC8MnIdqaupqwuhyhEF+rycHioMmWqPp79/IaiMx+Pr/XqhqYzmvg1U9LJxmYlX1"
    "qwJNpEZa1a8AAG6kSnu9qqiCDJRqg358/uqKgyZSXvrooGdaAylefvjoRDGBGFdefvjjKIEYf3vqgqIggRj91V/+"
    "wiCBGGPvv/+iIIEYfV9cfsRRgRhVlTUlh2qDQT0PC+NmYsIo8PheXsIogRj86Pr6oiCBGF5XV5UDMYEYpeVp8iMx"
    "gRjd6fs6KXuEQZff36LocmRB3re3ACl7Jlrtuv8qaoPESVf+qoApewVav60CnmqD5VEIILrVbaRJe3+rqy1pg+VR"
    "Lb9YtquLZmoAgHt67JNGYoDq//2Ki6RJJaWti6dqYzmgqqheyGpkQZY/KrVtpCVa3z8Lq46kDJQrKo9fjqTri6AK"
    "LpdtpAyUwmh6fwyUi4Pg4upqi4PpcmBoaKgJc+ZJXn766AZSAylf/qigpUEDKXX9ryuEQYEYV1d++KIggRjvjysi"
    "hEGBGFVVtQuncqEgrS0rqodqAjHg6Hh6IzGBGKD8Xn7CKIEY6PpVVSMxgRi1NyWNZDmBGN7WNS3lUeIolxc/P26k"
    "h2J76qKCq4uHYom11ygMlOhyV1WvgquLp2p3D+KfTaRmYr2AeuiLi+VR6gD1qm6kh2orKikJTaRDOfxYeOCHasEo"
    "AKupq2qDAjHqvzcv7JNGWomCgIJJg4RB1yr3dk2kxEn9qqstLZzIav2Cq+BNpCl79f+iq02kaoOrrQsKbaQMlOmr"
    "i79NnKuLwqj6/8yTanto+Hr6KntnWnh4eHhHUsVB/Hh4XOVJZDm9Ky4vBlICMV544IBkQeIo1asLL8RJQzktL79V"
    "BVpDOYDq/1WEQcIg4Pr4fuIogRh4WH7XQzmBGFVVtS/lUaIgffu+L0ZaIzH1f2rgJlriKD+1NS9upCl7AgsrCY6k"
    "aoP+euDgq4vocnxXvgjsk8hytavo2AycCHOu4Ks3y4unaqhXrIiKg2ZiAqnq6suLp2r4V1VVyHJDOV5Q2N5qgwVa"
    "CaurveyT6XKC61/VTZzocv3X/QMtnEqDVaojCm2kaoOJl3ioLZxqg7foq7xNnOyTOjm1/k2kDJSqfmj8LZyLg/74"
    "//Wriwlz6Hj+XulqBlLoeHheJlJkOej6fn7lSQMpKiu9tWdapUEqCqutZ1oCMVdccIACMcIgAAqq/AIxwiAAqvr7"
    "4iiBGICg/n5DOYEYVdUlCeVRoSCtqyoKyGqEQbUvCwLIaiMx+OB4XoRBAynY3rV/TZxDOQsLCy1upKuDoCqq9y2c"
    "CXOq4Pjeq4vIar76+Nfsk+hyL4v6X4qLh2KIAuBeSYNnYurgApUpewVSX16oqCl7xEnVv6oqSoMlWrWrAKAsnAlz"
    "vSsrr46sDJQf8vBdjqzsk9ZY6FVNnKuLoOALtS2cq4vYggLWDJSri4A/jNUsnMuLKK7+csyTSnu4+Ph6SntnWqDo"
    "eF5nWuVJ8Hh4XsVJhDl4enp+xUkDKbW9rwtnWqVBLS0tKwlzZ1qCoqv9CXPiKF74gACHYuIoVVX+/KRBoSBXLwCg"
    "5VEjMa0qCgsJc+VR9b2/L+yTyHL9qYuCh2IjMfj8fFykSSMxXr+3LW2kxUktCwsCjqTLi36oqoAtnEl7enh4+quL"
    "yGq1Kiquqospe178u6tqg0ZaXvz+vshyRlpd+uiICXNmYgsNra0pe+hylQ8vI6uLCXPVKysL7JNqg9UgAqLsk4uD"
    "X+jigm6ki4NV/Y8Ljqyri1X7qoAtnIqDXujo6gyUantfqKiDTZyLg3Wri7/sk+lqe+qo6AlzJlJ6eGh8JlLFQV74"
    "oIjlSWQ5f/qooAZSZDktNb2/iGLlSaqCq/2oYiMxCqr6fshq4iiA+n9V5UmBGHhXVVWiIIEYAlX3V6RJgRgL/VVV"
    "CXuBGCorLy3sk2qDCYuJiauLhEFeXPioy4tkQbUvAgDPrAyUvYmBq46ki4Pg8P5eq4tJe/jq6LBqg8hqiuJw3Cl7"
    "p2oAoGp+6HKHaiAKCwsJe8hyf4EtOyl7h2rX/qooq4MJe939vTfLi0l7r68qLAyUq4u9jf0WjqQMlLUrAwKOrC2c"
    "ggCiVa6s7JPg+H59baQMlH39vy5upMuL95dyYOyTSnsw4Op7y4uoYuB6f1+IYgZK6FhefiZS5knrjw+rBkqlQXx4"
    "YHjFSWQ5KgorqwZSZDkAoOh6hEEjMXz+r6qEQeIo9f/qYOIooSDe6IK64iiBGFdXfmCBGIEYAAAAAKdqoRg1tbXV"
    "q4sFUgICCwnsk0p7XHze3suLaoMdoSM/TZzLiwJ6f+rLi2qDrA26AIuLCXPi4mh4KXvIaj8vK7oJe8hyfur96Ql7"
    "p2or3r6oaoPocuqrrylqgyl73f8Dg4uDKXsvr64ry4tqgw+DAy2riyZaAIDgfgyUBVIACy21baSKg6gAqlWurAyU"
    "9erCA22k7JOLfb++baTsk39/oootnGqDf+6o2IuDh2J+fnj4iGLmSV5eeuAGSmQ5AKr+fsVJAymo+v5fxUlkOS2t"
    "9dXFSUMx4MBiasVJIzGrg61VhEHCIKIqvhcFUqEgVdbeWGM5gRhyeF7/wiCBGFd6cODiKIEYNfVV1yl7oSALLbXV"
    "ioMmUgAAKi3skyl7q743teyTKXsACqp67JMpe4L63lWKi+hy6Pha/il7yHKDg8J6CXvocuOre1kJe8hy2L7in0qD"
    "6HI9t727aoPoco4mLjdqg4diAgIAYIuLhEGAqP5fRmIjMagq/ldGYkM5KqCrrQlzBVK6lTUtrqxKeyutr7VtpKuL"
    "qO56+k2cioMAiqWXLZyKg3/riuqriwlzXnpgYMhqJlJ4+Pj4JlJkOX5+6KDFQQMpV1/64GQ5AykLCQn1pUFDMaoL"
    "Ly8GUuIoV/6qAmZaAzGVtb8+SXvBIP7q+NjFScIgr/dXqIRB4ih68v0vZDmBGF96+vjiKIEYv9d6wGZigRgLvVVV"
    "KXuBGAAKr9Upe6VJAACq1Sl75VEAgLrVSYNGWqDq/1UJe2dioAKvVQl7BVKo6Hpf6HLlUQKq/1UJe6RJAKq+Vwl7"
    "4igAqP5XyGojMeD+X11GYgMp/68LrSZaZDl9gID95VFkOS2uiotnYqRBCwuL/Sl7xUkKv9dV7JNGWgIr/VUMnIdi"
    "oKC7VeyTCXPoeuJ9SnvpamB6ovrpakdaeHjo6Gda5knioOh45kmEQXz8rq8DKYEYAgsLLyZSQzG1vS0tqGrlSb0/"
    "KwoJcyVaVniKgOhq5EleSWr+6XJDOf59ScsmWmQ59VX/8MVJAyle6oIAxUniKFX/qqiEQYEYV/6qAGQ5gRjVf+oA"
    "IzGBGCdVX6CkQYEYAv1Vf+VRoRgA/1VV5VGhGAD/VVXlUYEYqP9V/YRBgRioV9X/IzGiIPhVvyBEOcIg1buqCkM5"
    "AynDiivwhEECKa2/qgKEQeIot64KCsVJZDnJ7fr/BlJkOS0vv/0mWsVJeoACCadq5VHvL79fh2omWtf2eFUJc8VJ"
    "Ciq/VwlzxUmAgP5XqGLlSeB6VX3mSYQ5oOrg+KVB4yio+vpeAymBGC0tLT0mUkMxLS0tLQlzZ1qtCwupKXMFUmCo"
    "CPjIaqRJy8+3tulyRlppsCqraoPFSV544IqHaqRJ/3//+OVRZDleqviopEFDOQCgVADFSUM5Xv+jAqVJIzFV36qo"
    "hEHiKHr6+oCEQeIoVb+rC0Q54ihV9/6ohEHiKNWeOj6EQeIo97+uqCMx4igwKCYohEEjMb/X/4vlUQMxYnrvg8VJ"
    "AimtLa/6xUlDOWXKgn/lUSMxra+vD4RBIzEKDq6ARlpkOS21/f1nYoRBoILv9wZShEGq+PnVRlpkOa4LL9cGUoRB"
    "qvp4CwZShDmgggsn5UlEMXh4+KhkOeIofnr4gAMpgRg9PS0vBlIDKS8vL63paqRBAuJ6/8hqIzEuNbv6Z1ojOSan"
    "qqqIYgZKAqtVV2qDJlKLCq/9CXMmWmDA6v+HYsVJ9e+AqmdahEFX/4oAJlqEQf9//wrFSUMxeOKqCMVJZDnDf99+"
    "hEEjMauA4PojMQIpAKCgACMxAykAigioQzniKIqrqv0jMQIpoACgKqVBIzEFpfVVxUlDOcnVreuEQUM52116vyZa"
    "IzH/L7VVBlJDOS+813XFSUM5CqjK7aVJIzEo2l9X5UkDMbhfVVUGUiMx4uv91cVJQzHqK7depUEjMQ+8+PqkQUM5"
    "Dutr7aVBQzkCL7+3pUFEMX/44OpkOcIg1b2vKqVBIzEtq6v/xUlEMSqv7/UGUmQ5AAqvVQZShDmouL79BkqEOaju"
    "39dGWmQ5AguvV0daQzGg+P9VJlIjMSq6/9WoasVBKq/9Vahi5UmoCj+9iGLESa3qgApHWmQ5eOL4+IRBAzFf6oCL"
    "IzHiIKD4+OgDMcIgqKrvfwMpoSCoqP7eAzHCICr/tf1kQeIov6s1taVJQzn6Ku9thEECKf7++HpDOcIgDqv6f2Q5"
    "wiCCqvt9QzniKACqq/1DOeIg6Pp+fyMxwiArv5XVZDniKKLq/29EOeIgoKqvvWQ5AymKr/VVxUEjMQsvvS3FSWQ5"
    "78LqX4Q54iiAoOh+hDlkOTcLgktkOcIgqOh4fiMxoRgAqv//ZDnCIAKqv/WEQQMpAoqr/YQ5IzEAguB+ZDmiIKD4"
    "fl8DKYEYoPr/VyMxgRgqr//1pUHCICov7f0GUkMxC6u9P0dapUEK7VXeBlJkOfzq615kOeIogOB4fAMpoiCg+l5X"
    "wiCBGACoqorCIIEYAKr++sIggRgKL68vZDnCIK8t/f2kQeIoCr739SMxwiCA6Hh+4iiBGOj6/l/CIIEYCi//9cIg"
    "gRgAAKr/wiCBGACu/vXCIIEYAiq//wMpoSCCq7/14iiiIKjouHoDKaEgKi8vt2Q5AykDAqv9ZDnCIKDqfl8DKYEY"
    "4Pj/X+VJwiD1vS0tJlLCIF/+qIBHWgMprS0LCmdaQzl+euigxUmhGFdf+uAjMYEYVf+qAIQ5gRj1vyoCpEHiKFVf"
    "/PilQaEYV/+qAoRBwiBV/6qAQznCIFf/6gBEOaEgV/+rCiMxgRjX/6oAQznCIFX/qgADMYEYV/6oAAMxgRj9r6qA"
    "BUoCKS0vL6oJc+VJ/+qvDchq5Um1/76gCXNGWn77ry/Li6RBX/+qCgyUhEFVf6oAaoPESVVVqoDockM5V9f6IAhz"
    "pUH1/+qgKXOkQVX/qwJqe4RBVf+qKkp7pEFVf/qoh2IjMVf/6gAmWmQ5fesCAOVJIzFX+vj4IzECKcCAgIBkOUMx"
    "Aq766mp7pEEtLS0tq4NmWnhw+P4tnGZi9fXtgm2kJWIqC73pr6wpe6CCAA3OrGp7V/4qAq6si4NV+ujALJzIcvqg"
    "omDskwl79T/gQwyUKXPXfnjry4sJc16+pSXsk+hqfeqioKuLRlq36mDgqGKEQV76qgDlSaEg+vh4eIRBQzGrK62t"
    "yGqEOSsvra2OpKdqt7V9g46kyHIOKqIJjqTocqf23FAMnEZiN156fiykJVoAqv3VDJRmYgDqfeoMnIdq4CudVaqL"
    "JlqK/HJ9ioNmYo8nFYosnIdqL+reVSyc6HL2vS+J7JPoavCowmIpc0ZaalyngiZSYRh6eHh4hEHCICorLS2OpIRB"
    "VaU1u6+sh2otJSa0z6wmYgcmJjZupOhycGLq6kmDBVrAoupiq4ukSfWXL8OKgwVaNat8XWqD4iiqvLb3yGpDOSDg"
    "tRWLi2M5gKL99+yT5VHe+IsvbaTocosrq2cslEVaujYPg8uL5Uno+HhexUGBGHh4eHqEQcIgrbkrLuyTBVLJz+/1"
    "rqwmYr4vtXdtpAI5LC43NeyTZ2J6aH5Xh2ojMfKy6variyZa8r79KWqDh2p9+vsOCXOhIK6qiYGHYiMxfrq7goqD"
    "AjG2/m/Lq4tGWtf/uzPLi0Zarq//1MuLCXODqXv6SXulQVx++qAmUuIgXn764EZa4ij/zy8nLJzBKC8tq7+Ki8Ew"
    "7OqL7Qyc4jAlBQ8PCXtjQehoeF4pe6Egvhc3J+yTBVIKinr1iotjOQCqWt5qgwIxwav68yl7BVJ47q0NSoPFScvX"
    "lubLk+VRIdd19Y6kxEn46v9bDJTHai8LC6ktnKhi+Oj4fshqZDn44PhehEGBGA7+lrZmYoEgDu/tbcRRYRj64v5e"
    "iouhKI2JicPlWcIo/lpweuhygRjltTUlaoMFUsFAjt+HYoEgtr7qoE2kwijpzY0viosmWuX9+vCKg6RJx0dHb4dq"
    "IzE2p/krLZykQePjeleKgwVSCy+t9Up7Yzng+H5fpUGhGPh+fl5DMYEYWPIvt6RJgRhzcP7X5VGBGF/VlTdJg8Io"
    "4+L4XmRBgRh4XlzfCXOhICUl9fXIaiMxeKP9XOyTIzkvtf21DJwjOZbc+urrk0Zi4IKJCcuTQzl6evi4ioNDOeD4"
    "enrrk6RB/fX/JU2cZmJ9/S0Aq4uEQVd64IAGUqEYX15eeIQ5gRhXX3riIzGBGF99XT+GaqEgJS2L4iVaoSBcVldV"
    "AzGBGNXl6TPsk8Io9eWFDYqL5VH1rasK7JMFWvX+qoptpIdiryUvPSykY0Gv7/bc7JOkSZi/Jw1qg8RJ/tevL46k"
    "yGoNq/+qbqSri4CrrastnClzevrg6ulyQzF++OjoR1ojMWurLy0mWsIovf/WWOVRgRjg6v9fpEmBGFfVJQnIagIx"
    "9e3D4k2cAzENLSU1bqTocnr4oOrLi+hyCygu54qLyGq++uDXCXtjQWBq/ijLk2diif0tKk2kCXO1K4CILZyri9/s"
    "oKstnKuLAoqq7eyTh2Kg4Oh6qGKEOfh4fl5HWgMpLSsLC+lyAjFgAqpe5UmBGP+oVlXIcoEYqyovNcuLZDlycGCg"
    "bqRDOTUlCwptpGqDemBYfmqDqGqDAKh+CXtmYlbqqitqg2Ziq62vKuyTKXutCysrrqyLg9e/CqKOpKuLf/i4rk2c"
    "i4P3u+t4zJMmUnp4fl8GUoQ5euDg4OVJZDkCy8tthEECKd7KoJuEOYEYX39v/OVRgRgV1VVXi4OhIAACAy3sk0l7"
    "CgsL7cuLCXvqYGh/CXvIcumrovxJg8hypSW/v2qDKXs/Ii1Ni4tDOQCA+F8snKRJAgv/1Y6kioOqoKPpLZyKg/jg"
    "8K3Li+ZJfn76+AZSAynofn7o5knCIKu/vS0IcyMx1f+qCodiAilcfKgopUnCIF576gAFUoEYNVd/qil7oSACrVVf"
    "CXuhIACq/VUJe6EYgKL/VchywigAqlVVyHKhIOD/9f/lUSMxi4NV/2dihEEtv9VViovlSQv11/3skyZagK/1VSlz"
    "5UnggOhXR1oDKeCo+n7lSYEYLS0tLQlzpEGCgtr/qGqlQQoLrf8pe+VRVniC60daZEFXX/oA5VFDOV/66qCEQQIp"
    "3igAiGQ54ij1Lr7uQzkDKfv46v+kSSMxzS+5tcVJIzGpqy+fxUlDOfnjAq9GWgMxC6v/VQZSIzEouv79BkpDOQoq"
    "//fFSeMoePiqq4Q54iglCuBg5knCIAKq/9UGSiMxgOr/fSZSoiCA6l9XZ1qhIAqv/dWHYmQ5oAK//SZS4ij4uPp6"
    "IzHCIKj+XlXiKIEYACq+34RB4igLCa3dZDmBGKro+n5DMYEYACr/dSMxgRiouv/VIzGiIAAg+32kQaIgKi+traVB"
    "gRiA4PpfqGLiKH3tiS/IamQ5feuLKGqD4ihVV/4CCXPBIHV//6CnasIgVf+qAAlz4ihVVf+CJlKiIFX/rgCkSaEg"
    "Vf/q6ClzYzk1NbX1TZyHYtanDSqurGZqCyvbfo6sBVqqAKr9DJyHario+n2ri6dq6jgpecuTyGpeyIqC6GrCIP5y"
    "eGCKiyMxlTUltU2k5VEzqrufTZzFUej4fF4pe+VRLeKoA6hqhEGI3XvzaoPlSeAttS8slIdi8jqv58uLoiB4fn76"
    "KXvCID+r/dWKi8EoHjs3tQh7gRj4vt+fiosjMYDqWvqKi8VJ+7e5wehyY0EqutK67JMFUiwvutfsk+Ig6Ph+X0M5"
    "gRjO61fch2qhIIXNcVqKg6IgldXVNSl7ZDk+1asA65PEUYc+smNqg8VJxmx+sy2c5VH1KQIKy4vCIF544ODIagIp"
    "33uL60ZaoSBelS8VbaRDORWflixNnOhyvPj8fCl75VFg+C4ibqTIcr2NqwstnKuLDvrcYKuLpUFweFx+h2LiKHr/"
    "/w0FUmEQ33/soMuLwiAAA7VXiosDMaCgqlUpe+IoAADqVcuThEEo19VVLJwmWoAArVUpe0QxfHj4fshqwiANrf1f"
    "yGriKIIK719GWsIo6qACrcVJwiD/+nhchEGhGCoqL7WEQaIgAgK+VwZSwiCir/dVxUnCIOCqq3kMlGQ51f2tLU2k"
    "4ihV+gKqq4sjMVX/AKiri+IoVX94YMuTQzkNqf3Vy4tkQbiu52XocgVSJRe7c4qD4ihg4sJqBlKhIDXl+hAMnIEg"
    "/a2LigycRlp7fjYvLZxDMXvC4OCHYqIgXusD/8uT4iiC/V9/SoPCIKD//V3Li8Ig4Or/1auLpEF9AaPdaoNEOV/A"
    "y+5qg+IolSevfwycQznugu9VKXtDMeKqCb+oauVJAgEBAWdaZ1oAAAAA"
)


@dataclass
class Spot:
    texture: str  # the canvas's texture, as the model names it
    model: str  # the model's pack name
    cell: str  # the cell's label
    ref: object  # the placed object, as build_cells knows it
    pos: tuple  # where it is in the cell


def dds() -> bytes:
    """The canvas, as a DDS file."""
    return base64.b64decode(_DDS)


def _tier(model: str) -> int | None:
    base = normalize(model).rsplit("/", 1)[-1]
    return next((i for i, words in enumerate(KEYWORDS) if any(w in base for w in words)), None)


def pick(model_textures: dict[str, list[str]], placements: dict[str, list[tuple]]) -> Spot | None:
    """The placed object to give the canvas; None if none qualifies.
    model_textures: each model's textures (pack names); placements: each
    model's placed objects, as (cell, ordinary interior, reference,
    position) (cells.placements_by_model)."""
    others: set[str] = set()  # textures that models of other kinds use
    for model, textures in model_textures.items():
        if _tier(model) is None:
            others.update(normalize(t) for t in textures)
    best = None
    for model, textures in model_textures.items():
        m = normalize(model)
        tier = _tier(m)
        inside = [p for p in placements.get(m, []) if p[1]]
        if tier is None or not inside:
            continue
        named = [t for t in textures if any(w in normalize(t) for w in CANVAS_WORDS)]
        own = [t for t in textures if normalize(t) not in others]
        canvas = sorted(named) or sorted(own)
        if not canvas:
            continue
        key = (tier, zlib.crc32(m.encode()))
        if best is None or key < best[0]:
            spot = min(inside, key=lambda p: zlib.crc32(f"{p[0]}|{p[2]}".encode()))
            best = (key, Spot(canvas[0], m, spot[0], spot[2], spot[3]))
    return best[1] if best else None


def free_name(name: str, taken: set[str]) -> str:
    """A pack name as long as name, not in taken (normalized names): the
    end of its stem changed."""
    stem, dot, ext = name.rpartition(".")
    for width in (1, 2):
        head = stem[:-width]
        for i in range(len(NAME_CHARS) ** width):
            tail = ""
            for _ in range(width):
                i, c = divmod(i, len(NAME_CHARS))
                tail += NAME_CHARS[c]
            candidate = f"{head}{tail}{dot}{ext}"
            if normalize(candidate) not in taken and normalize(candidate) != normalize(name):
                return candidate
    raise ValueError(f"no free name like {name}")


def texture(original_gtx: bytes | None, max_size: int = 512) -> bytes:
    """The canvas as a .gtx: CMPR, or, when the texture it replaces has
    see-through texels, RGB5A3 with that texture's alpha (its shape)."""
    image = read_dds(dds(), "canvas")
    original = read_gtx(original_gtx) if original_gtx else None
    if original is None or not original.has_alpha:
        tex, _warnings = convert(image, max_size=max_size)
        return write_gtx(tex)
    ow, oh, orgba = decode_gx_level(original, 0)
    chunks = []
    for level in range(len(image.levels)):
        w, h = image.level_size(level)
        rgba = bytearray(level_rgba(image, level))
        for y in range(h):
            for x in range(w):
                rgba[(y * w + x) * 4 + 3] = orgba[((y * oh // h) * ow + x * ow // w) * 4 + 3]
        chunks.append(rgba_level_to_16bit(bytes(rgba), w, h, GX_TF_RGB5A3))
    tex = GxTexture(image.width, image.height, GX_TF_RGB5A3, len(chunks), True, b"".join(chunks))
    return write_gtx(tex)
